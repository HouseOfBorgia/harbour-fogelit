#include "birdnetengine.h"
#include "audiocapture.h"
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QLocale>
#include <QDateTime>
#include <QDebug>
#include <QtMath>
#include <QSaveFile>
#include <QMap>
#include <QSet>
#include <QUrl>
#include <QSettings>
#include <QByteArray>
#include <QMetaType>
#include <QTimer>
#include <QPointer>
#include <QCryptographicHash>
#include <QtConcurrent/QtConcurrentRun>
#include <QThread>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <sailfishapp.h>

#ifdef HAS_LITERT
#include "inferenceworker.h"
#endif

// BirdNET+ V3.0 Global 12K. Two plain files, no zip:
//  * FP16 pruned TFLite (~68 MB) — 32 kHz, 3 s (96000 samples) input
//  * Labels.csv (~8 MB) — 11725 rows in classifier output order
// Zenodo returns 403 to the QNetworkAccessManager default "Mozilla/5.0"
// User-Agent, so every request sends an explicit UA. Each file has a
// record-URL fallback in case the API endpoint is blocked by a carrier.
static const char *kModelFileName = "model-v3.tflite";
static const char *kLabelsFileName = "labels-v3.csv";
static const char *kManualModelFileName = "BirdNET+_V3.0_Global_12K_FP16_pruned.tflite";
static const char *kManualLabelsFileName = "BirdNET+_V3.0_Global_12K_Labels.csv";
static const char *kStagingSubDir = "harbour-fogelit/models";
static const int kChunkSamples = 96000; // 3 s @ 32 kHz
static const int kSwitchDelayMs = 3000;
static const int kCurrentHoldMs = 8000;
static const int kCurrentFadeMs = 2000;
static const int kCurrentLifetimeMs = kCurrentHoldMs + kCurrentFadeMs;
static const int kNetworkStallTimeoutMs = 60000;

// Official BirdNET Geomodel V3.0.4, bundled in the RPM. It is a separate
// [lat, lon, week] -> 14,082 occurrence-probability model used only as an
// on-device post-filter for the acoustic results.
static const char *kGeoModelFileName =
    "BirdNET+_Geomodel_V3.0.4_Global_14K_FP16.tflite";
static const char *kGeoLabelsFileName =
    "BirdNET+_Geomodel_V3.0.4_Global_14K_Labels.txt";
static const qint64 kGeoModelBytes = 7705320;
static const qint64 kGeoLabelsBytes = 671823;
static const char *kGeoModelSha256 =
    "bee9d29461404c76f812798747288f40d6e0143ce72dd825872a5b8785732e1f";
static const char *kGeoLabelsSha256 =
    "8250b457e45d43fc3e77b5cbd06a1d311baf585ab9c51ed8d42e011d98534835";
static const int kGeoClasses = 14082;
static const int kGeoRecomputeDelayMs = 600;

struct ModelDownloadSpec {
    const char *urls[2];
    const char *dest;
    qint64 size;
    const char *stagedName;
    const char *sha256;
};
static const ModelDownloadSpec kDownloads[] = {
    {
        {
            "https://zenodo.org/api/records/24162518/files/"
            "BirdNET%2B_V3.0_Global_12K_FP16_pruned.tflite/content",
            "https://zenodo.org/records/24162518/files/"
            "BirdNET%2B_V3.0_Global_12K_FP16_pruned.tflite?download=1"
        },
        kModelFileName, 70884524, kManualModelFileName,
        "f1fcdefebfba04b34fb9d8856b318c4d924738f2a78087d6d0950cdcce215a88"
    },
    {
        {
            "https://zenodo.org/api/records/24162518/files/"
            "BirdNET%2B_V3.0_Global_12K_Labels.csv/content",
            "https://zenodo.org/records/24162518/files/"
            "BirdNET%2B_V3.0_Global_12K_Labels.csv?download=1"
        },
        kLabelsFileName, 8007144, kManualLabelsFileName,
        "88d976477fac81127ac8ac4c215c37749d0a6537944112ea606d321317cb7640"
    }
};
static const int kDownloadCount = int(sizeof(kDownloads) / sizeof(kDownloads[0]));
static const int kDownloadUrls = int(sizeof(kDownloads[0].urls) / sizeof(kDownloads[0].urls[0]));
static const qint64 kDownloadTotalBytes = 70884524 + 8007144;

static bool isTfliteHeader(const QByteArray &head)
{
    return head.size() >= 8 && head.mid(4, 4) == QByteArrayLiteral("TFL3");
}

static bool isLabelsHeader(const QByteArray &head)
{
    return head.contains("scientific_name") && head.contains("taxon_group");
}

static QString bundledDataPath(const QString &relative)
{
    const QUrl url = SailfishApp::pathTo(relative);
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

static bool verifyBundledFile(const QString &path, qint64 expectedSize,
                              const char *expectedSha256)
{
    QFile f(path);
    if (!f.exists() || f.size() != expectedSize || !f.open(QIODevice::ReadOnly)) {
        qWarning() << "[geo] invalid bundled asset" << path
                   << "size" << f.size() << "expected" << expectedSize;
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buffer[256 * 1024];
    while (!f.atEnd()) {
        const qint64 got = f.read(buffer, sizeof(buffer));
        if (got <= 0) return false;
        hash.addData(buffer, int(got));
    }
    const bool ok = hash.result().toHex() == QByteArray(expectedSha256);
    if (!ok) qWarning() << "[geo] checksum mismatch for bundled asset" << path;
    return ok;
}

// Browser/manual acquisition: the user puts the two exact V3 filenames into
// Documents/harbour-fogelit/models/. Hash and copy off the GUI thread, and
// only commit the app-private files after both sources pass size + SHA-256.
static ModelImportResult importStagedModelsFrom(const QString &stagingDir,
                                                const QString &destDir)
{
    struct Pending { QSaveFile *out; QString dest; };
    QList<Pending> pending;
    auto cleanup = [&pending]() {
        for (const Pending &p : pending) delete p.out;
        pending.clear();
    };

    if (!QDir().mkpath(destDir)) {
        return { false, QObject::tr("Cannot create the private model directory") };
    }

    for (int i = 0; i < kDownloadCount; ++i) {
        const ModelDownloadSpec &spec = kDownloads[i];
        const QString src = stagingDir + QStringLiteral("/")
                            + QString::fromUtf8(spec.stagedName);
        QFile in(src);
        if (!in.open(QIODevice::ReadOnly)) {
            cleanup();
            return { false, QObject::tr("Missing file: %1").arg(QString::fromUtf8(spec.stagedName)) };
        }
        if (in.size() != spec.size) {
            cleanup();
            return { false, QObject::tr("Wrong size: %1").arg(QString::fromUtf8(spec.stagedName)) };
        }
        const QByteArray head = in.read(256);
        in.seek(0);
        const bool headerOk = i == 0 ? isTfliteHeader(head) : isLabelsHeader(head);
        if (!headerOk) {
            cleanup();
            return { false, QObject::tr("Unrecognised file: %1").arg(QString::fromUtf8(spec.stagedName)) };
        }

        const QString dest = destDir + QStringLiteral("/") + QString::fromUtf8(spec.dest);
        QSaveFile *out = new QSaveFile(dest);
        out->setDirectWriteFallback(false);
        if (!out->open(QIODevice::WriteOnly)) {
            delete out;
            cleanup();
            return { false, QObject::tr("Cannot stage model file for import") };
        }

        QCryptographicHash hash(QCryptographicHash::Sha256);
        char buffer[256 * 1024];
        qint64 total = 0;
        bool ioOk = true;
        while (!in.atEnd()) {
            const qint64 got = in.read(buffer, sizeof(buffer));
            if (got <= 0) { ioOk = false; break; }
            hash.addData(buffer, int(got));
            if (out->write(buffer, got) != got) { ioOk = false; break; }
            total += got;
        }
        const QByteArray digest = hash.result().toHex();
        if (!ioOk || total != spec.size
                || digest != QByteArray(spec.sha256)) {
            delete out;
            cleanup();
            return { false, QObject::tr("Checksum failed: %1").arg(QString::fromUtf8(spec.stagedName)) };
        }
        pending.append({ out, dest });
    }

    for (const Pending &p : pending) {
        if (!p.out->commit()) {
            cleanup();
            return { false, QObject::tr("Could not install the imported model") };
        }
    }
    cleanup();
    return { true, QObject::tr("BirdNET+ V3.0 model imported and verified") };
}

BirdNetEngine::BirdNetEngine(QObject *parent) : QObject(parent)
{
    m_net = new QNetworkAccessManager(this);
    // Persisted user choices (date/GPS toggles, threshold, sensitivity,
    // weighted range model)
    QSettings s;
    m_useDate = s.value(QStringLiteral("useDate"), true).toBool();
    m_useLocation = s.value(QStringLiteral("useLocation"), true).toBool();
    m_onlyBirds = s.value(QStringLiteral("onlyBirds"), true).toBool();
    m_threshold = s.value(QStringLiteral("threshold"), 0.30).toFloat();
    m_sensitivity = s.value(QStringLiteral("sensitivity"), 1.0).toFloat();
    m_metaExtended = s.value(QStringLiteral("metaExtended"), true).toBool();
    m_metaInfluence = s.value(QStringLiteral("metaInfluence"), 1.0).toFloat();
    m_manualUse = s.value(QStringLiteral("manualUse"), false).toBool();
    m_manualLat = s.value(QStringLiteral("manualLat"), 60.1699).toDouble();
    m_manualLon = s.value(QStringLiteral("manualLon"), 24.9384).toDouble();
    m_saveDetections = s.value(QStringLiteral("saveDetections"), false).toBool();
    m_geoMode = qBound(0, s.value(QStringLiteral("geoMode"), 1).toInt(), 2);
    m_geoFilterMode = qBound(1, s.value(QStringLiteral("geoFilterMode"), 1).toInt(), 2);
    // Explicit test hook. The mock backend is never selected implicitly.
    m_mockTest = s.value(QStringLiteral("selftest/mockBackend"), false).toBool();

    // The label map is tiny and bundled. Load it up front so Settings can show
    // real mapping coverage even before the native backend has started.
    loadGeoLabels();
    updateLocale();

    m_geoTimer.setSingleShot(true);
    m_geoTimer.setInterval(kGeoRecomputeDelayMs);
    connect(&m_geoTimer, &QTimer::timeout,
            this, &BirdNetEngine::requestGeomodelUpdate);
    m_weekTimer.setSingleShot(false);
    m_weekTimer.setInterval(10 * 60 * 1000);
    connect(&m_weekTimer, &QTimer::timeout, this, [this]() {
        if (currentGeoWeek() != m_lastGeoWeek) {
            m_lastGeoWeek = currentGeoWeek();
            requestGeomodelUpdate();
        }
    });
    m_lastGeoWeek = currentGeoWeek();

    // Debounced current detection: a different species must stay the top
    // challenger for three seconds before it replaces the pinned card/cover.
    m_switchTimer.setSingleShot(true);
    m_switchTimer.setInterval(kSwitchDelayMs);
    connect(&m_switchTimer, &QTimer::timeout,
            this, &BirdNetEngine::onSwitchChallengeTimeout);
    m_expiryTimer.setSingleShot(false);
    m_expiryTimer.setInterval(500);
    connect(&m_expiryTimer, &QTimer::timeout,
            this, &BirdNetEngine::onCurrentExpiryTimeout);
    updateStagedModelsAvailable();

#ifdef HAS_LITERT
    // QVector<float> crosses the GUI -> worker -> GUI boundaries by value.
    qRegisterMetaType<QVector<float> >("QVector<float>");

    // The native runtime must never run on the GUI thread. It owns the model
    // and all TFLite buffers; this object only dispatches chunks to it.
    m_inferThread = new QThread(this);
    m_inferThread->setObjectName(QStringLiteral("fogelit-inference"));
    m_inferWorker = new InferenceWorker(); // no parent: moved to the thread
    m_inferWorker->moveToThread(m_inferThread);

    connect(m_inferWorker, &InferenceWorker::initialized,
            this, &BirdNetEngine::onWorkerInitialized, Qt::QueuedConnection);
    connect(m_inferWorker, &InferenceWorker::scoresReady,
            this, &BirdNetEngine::onWorkerScores, Qt::QueuedConnection);
    connect(m_inferWorker, &InferenceWorker::geoInitialized,
            this, &BirdNetEngine::onGeoInitialized, Qt::QueuedConnection);
    connect(m_inferWorker, &InferenceWorker::geoScoresReady,
            this, &BirdNetEngine::onGeoScoresReady, Qt::QueuedConnection);
    connect(m_inferWorker, &InferenceWorker::timing,
            this, &BirdNetEngine::onWorkerTiming, Qt::QueuedConnection);
    m_inferThread->start();
#endif
}

BirdNetEngine::~BirdNetEngine()
{
    if (m_net) {
        const QList<QNetworkReply *> replies = m_net->findChildren<QNetworkReply *>();
        for (QNetworkReply *reply : replies) reply->abort();
    }
    if (m_importWatcher) {
        m_importWatcher->cancel();
        m_importWatcher->waitForFinished();
        m_importWatcher->deleteLater();
        m_importWatcher = nullptr;
    }
    m_switchTimer.stop();
    m_expiryTimer.stop();
    m_geoTimer.stop();
    m_weekTimer.stop();
#ifdef HAS_LITERT
    m_listening = false;
    m_pendingValid = false;
    m_pendingChunk.clear();
    if (m_inferThread && m_inferWorker) {
        // Ask the worker, on its own event loop, to hand itself back to the
        // GUI thread before the loop stops. Any in-flight predict() is queued
        // ahead of this call, so there is no concurrent LiteRT teardown.
        QMetaObject::invokeMethod(m_inferWorker, "handBackTo",
                                  Qt::BlockingQueuedConnection,
                                  Q_ARG(QObject *, thread()));
        m_inferThread->quit();
        m_inferThread->wait();
        delete m_inferWorker;
        m_inferWorker = nullptr;
        m_inferThread = nullptr;
    }
#endif
}

void BirdNetEngine::setBackend(const QString &b)
{
    if (m_backend == b) return;
    m_backend = b;
    emit backendChanged();
}

void BirdNetEngine::setCaptureError(const QString &message)
{
    if (m_captureError == message) return;
    m_captureError = message;
    emit captureErrorChanged();
}

void BirdNetEngine::onCaptureFailed(const QString &message)
{
    qWarning() << "[birdnet] audio capture failed:" << message;
    setCaptureError(message);
    if (m_listening) {
        m_listening = false;
        emit listeningChanged();
    }
#ifdef HAS_LITERT
    m_pendingValid = false;
    m_pendingChunk.clear();
#endif
}

void BirdNetEngine::updateLocale()
{
    QString loc = QLocale::system().name(); // e.g. "fi_FI", "de_DE"
    QString shortLoc = loc.left(2).toLower();
    // BirdNET+ V3.0 Labels.csv columns: common_name_<lang> (en, de, fi, sv, …).
    static const QSet<QString> supported = {
        "en", "ar", "bg", "ca", "cs", "cy", "da", "de", "es", "et", "fa",
        "fi", "fr", "he", "hr", "hu", "it", "ja", "ko", "lt", "nl", "no",
        "pl", "pt", "ru", "sk", "sr", "sv", "tr", "uk", "zh"
    };
    const QString resolved = supported.contains(shortLoc)
                             ? shortLoc : QStringLiteral("en");
    if (m_uiLocale != resolved) {
        m_uiLocale = resolved;
        m_labelsLoaded = false; // reloaded by the next checkModel()
    }
    emit uiLocaleChanged();
}

QString BirdNetEngine::modelDir() const
{
    QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                + QStringLiteral("/models");
    QDir().mkpath(d);
    return d;
}

QString BirdNetEngine::stagingDir() const
{
    QString d = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                 + QStringLiteral("/") + QString::fromUtf8(kStagingSubDir);
    QDir().mkpath(d);
    return d;
}

bool BirdNetEngine::canImportStagedModels() const
{
    for (int i = 0; i < kDownloadCount; ++i) {
        QFileInfo fi(stagingDir() + QStringLiteral("/")
                     + QString::fromUtf8(kDownloads[i].stagedName));
        if (!fi.exists() || fi.size() != kDownloads[i].size) return false;
    }
    return true;
}

void BirdNetEngine::updateStagedModelsAvailable()
{
    const bool available = canImportStagedModels();
    if (m_stagedModelsAvailable == available) return;
    m_stagedModelsAvailable = available;
    emit importStatusChanged();
}

void BirdNetEngine::importStagedModels()
{
    if (m_importWatcher) return;
    if (!canImportStagedModels()) {
        m_importStatus = tr("Put both exact V3 files in Documents/harbour-fogelit/models first");
        emit importStatusChanged();
        emit importFinished(false, m_importStatus);
        return;
    }

    m_importStatus = tr("Verifying and importing model…");
    emit importStatusChanged();
    auto *watcher = new QFutureWatcher<ModelImportResult>(this);
    m_importWatcher = watcher;
    connect(watcher, &QFutureWatcher<ModelImportResult>::finished,
            this, &BirdNetEngine::onImportFinished);
    watcher->setFuture(QtConcurrent::run(importStagedModelsFrom,
                                         stagingDir(), modelDir()));
}

void BirdNetEngine::onImportFinished()
{
    if (sender() != m_importWatcher) return;
    auto *watcher = static_cast<QFutureWatcher<ModelImportResult> *>(sender());
    const ModelImportResult result = watcher->future().result();
    m_importStatus = result.message;
    if (result.ok) {
        checkModel();
        emit modelsImported();
    }
    emit importStatusChanged();
    emit importFinished(result.ok, result.message);
    updateStagedModelsAvailable();
    watcher->deleteLater();
    if (m_importWatcher == watcher) m_importWatcher = nullptr;
    emit importStatusChanged(); // importing flag changed
}

QString BirdNetEngine::labelsCsvPath() const
{
    const QString dir = modelDir();
    const QStringList names{
        QString::fromUtf8(kLabelsFileName),
        QStringLiteral("BirdNET+_V3.0_Global_12K_Labels.csv")
    };
    for (const QString &name : names) {
        QFileInfo fi(dir + QStringLiteral("/") + name);
        if (!fi.exists() || fi.size() != kDownloads[1].size) continue;
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly) && isLabelsHeader(f.read(256)))
            return fi.absoluteFilePath();
    }
    return QString();
}

void BirdNetEngine::checkModel()
{
    const bool wasReady = m_modelReady;
    const QString statusBefore = m_downloadStatus;
    m_modelReady = !audioModelPath().isEmpty() && !labelsCsvPath().isEmpty();
    if (m_modelReady) {
        if (!m_labelsLoaded || m_loadedLabelsLocale != m_uiLocale) loadLabels();
        if (!m_labelsLoaded) {
            m_modelReady = false; // invalid labels already set a specific status
        } else {
            m_downloadStatus = tr("BirdNET+ V3.0 model ready — offline");
            qInfo() << "[birdnet] model ready in" << modelDir()
                    << "labels" << m_orderedSci.size();
        }
    }
    if (!m_modelReady && m_downloadStatus == statusBefore) {
        m_downloadStatus = tr("BirdNET+ V3.0 model not yet downloaded");
    }
    // MainPage's onModelReadyChanged handler calls start(), which itself
    // calls checkModel(). Emitting unconditionally here would recurse
    // forever and starve the QML event loop.
    if (m_modelReady != wasReady) emit modelReadyChanged();
    emit downloadStatusChanged();

    // The Geomodel is bundled, but it is only loaded when the acoustic model
    // is ready and the user has not disabled the filter.
    if (m_modelReady) requestGeoInit();
    else if (m_geoMode == 0) setGeoStatus(tr("Geomodel off"));
    else setGeoStatus(tr("Geomodel needs the acoustic model"));
}

void BirdNetEngine::downloadModel()
{
    // First launch: two plain files from Zenodo. No zip, no external unzip,
    // no SailJail process launch. QSaveFile keeps partial downloads invisible.
    if (m_downloading || m_modelReady) return;
    m_downloading = true;
    m_downloadStatus = tr("Downloading BirdNET+ V3.0 model (68 MB)…");
    m_downloadProgress = 0;
    emit downloadStatusChanged();
    emit downloadProgressChanged();
    startModelDownload(0, 0);
}

void BirdNetEngine::startModelDownload(int fileIndex, int urlIndex)
{
    if (fileIndex >= kDownloadCount) {
        m_downloading = false;
        m_downloadProgress = 1.0;
        emit downloadProgressChanged();
        emit downloadStatusChanged();
        checkModel();
        emit downloadFinished(m_modelReady);
        return;
    }

    const ModelDownloadSpec &spec = kDownloads[fileIndex];
    const QString dest = modelDir() + QStringLiteral("/") + QString::fromUtf8(spec.dest);
    QFileInfo existing(dest);
    if (existing.exists() && existing.size() == spec.size) {
        qInfo() << "[birdnet] already cached" << dest << existing.size() << "bytes";
        startModelDownload(fileIndex + 1, 0);
        return;
    }
    if (existing.exists()) {
        // A truncated file from an interrupted older download must not be
        // treated as a valid cache entry.
        qWarning() << "[birdnet] discarding wrong-size cache" << dest
                   << existing.size() << "expected" << spec.size;
        QFile::remove(dest);
    }
    if (urlIndex >= kDownloadUrls) {
        m_downloading = false;
        m_downloadProgress = 0;
        m_downloadStatus = tr("Download failed: no mirrors left");
        emit downloadProgressChanged();
        emit downloadStatusChanged();
        emit downloadFinished(false);
        return;
    }

    const QString url = QString::fromUtf8(spec.urls[urlIndex]);
    qInfo() << "[birdnet] download" << (fileIndex + 1) << "of" << kDownloadCount
            << "URL" << (urlIndex + 1) << "of" << kDownloadUrls << url;

    qint64 before = 0;
    for (int i = 0; i < fileIndex; ++i) before += kDownloads[i].size;
    const double base = double(before) / double(kDownloadTotalBytes);
    const double span = double(spec.size) / double(kDownloadTotalBytes);

    auto fail = [this, fileIndex, urlIndex](const QString &why) {
        qWarning() << "[birdnet] download failed:" << why;
        if (urlIndex + 1 < kDownloadUrls) {
            m_downloadStatus = tr("Retrying mirror…");
            emit downloadStatusChanged();
            startModelDownload(fileIndex, urlIndex + 1);
        } else {
            m_downloading = false;
            m_downloadProgress = 0;
            m_downloadStatus = tr("Download failed: %1").arg(why);
            emit downloadProgressChanged();
            emit downloadStatusChanged();
            emit downloadFinished(false);
        }
    };

    struct StreamState {
        QSaveFile *out = nullptr;
        QCryptographicHash hash{QCryptographicHash::Sha256};
        qint64 received = 0;
        QByteArray head;
    };
    auto state = std::make_shared<StreamState>();
    state->out = new QSaveFile(dest);
    state->out->setDirectWriteFallback(false);
    if (!state->out->open(QIODevice::WriteOnly)) {
        delete state->out;
        m_downloading = false;
        m_downloadProgress = 0;
        m_downloadStatus = tr("Cannot write model file");
        emit downloadProgressChanged();
        emit downloadStatusChanged();
        emit downloadFinished(false);
        return;
    }

    QNetworkRequest req{QUrl(url)};
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    // Zenodo 403s the QNetworkAccessManager default "Mozilla/5.0" UA.
    req.setRawHeader("User-Agent", "harbour-fogelit/0.5.2 (SailfishOS)");
    req.setRawHeader("Accept", "*/*");
    QNetworkReply *rep = m_net->get(req);
    QPointer<QNetworkReply> weak(rep);

    // Abort only after no bytes arrive for a full minute; a slow but moving
    // 68 MB download is allowed to finish.
    QTimer *stallTimer = new QTimer(rep);
    stallTimer->setSingleShot(true);
    stallTimer->setInterval(kNetworkStallTimeoutMs);
    connect(stallTimer, &QTimer::timeout, rep, &QNetworkReply::abort);
    stallTimer->start();

    auto pump = [rep, state, base, span, spec, this]() {
        char buffer[256 * 1024];
        while (rep->bytesAvailable() > 0) {
            const qint64 got = rep->read(buffer, sizeof(buffer));
            if (got <= 0) break;
            state->hash.addData(buffer, int(got));
            if (state->head.size() < 256)
                state->head.append(buffer, qMin<qint64>(got, 256 - state->head.size()));
            if (state->out->write(buffer, got) != got) return false;
            state->received += got;
            m_downloadProgress = qBound(0.0, base + span * 0.98
                                        * double(state->received) / double(spec.size), 1.0);
            emit downloadProgressChanged();
        }
        return true;
    };

    connect(rep, &QNetworkReply::readyRead, this, [pump, stallTimer]() {
        stallTimer->start(kNetworkStallTimeoutMs);
        pump();
    });
    connect(rep, &QNetworkReply::downloadProgress, this,
            [stallTimer]() { stallTimer->start(kNetworkStallTimeoutMs); });

    connect(rep, &QNetworkReply::finished, this,
            [this, rep, weak, state, pump, fail, fileIndex, spec, dest, base, span, stallTimer]() {
        stallTimer->stop();
        Q_UNUSED(weak)
        if (!pump()) {
            delete state->out;
            rep->deleteLater();
            fail(tr("Cannot write model file"));
            return;
        }
        if (rep->error() != QNetworkReply::NoError) {
            const QString why = rep->errorString();
            delete state->out;
            rep->deleteLater();
            fail(why);
            return;
        }
        if (rep->url().scheme() != QStringLiteral("https")) {
            delete state->out;
            rep->deleteLater();
            fail(tr("Insecure redirect blocked"));
            return;
        }
        const QByteArray digest = state->hash.result().toHex();
        const bool headerOk = fileIndex == 0 ? isTfliteHeader(state->head)
                                             : isLabelsHeader(state->head);
        if (!headerOk || state->received != spec.size
                || digest != QByteArray(spec.sha256)) {
            qWarning() << "[birdnet] checksum failed" << dest
                       << "bytes" << state->received << "expected" << spec.size;
            delete state->out;
            rep->deleteLater();
            fail(tr("Download failed: checksum mismatch"));
            return;
        }
        if (!state->out->commit()) {
            delete state->out;
            rep->deleteLater();
            fail(tr("Cannot write model file"));
            return;
        }
        delete state->out;
        rep->deleteLater();
        qInfo() << "[birdnet] verified download" << dest
                << state->received << "bytes";
        m_downloadProgress = qMin(1.0, base + span);
        emit downloadProgressChanged();
        if (fileIndex + 1 < kDownloadCount) {
            m_downloadStatus = fileIndex == 0
                ? tr("Downloading labels (8 MB)…")
                : m_downloadStatus;
            emit downloadStatusChanged();
        }
        startModelDownload(fileIndex + 1, 0);
    });
}

// RFC 4180-ish line splitter. Labels.csv has 43 columns; common names can
// contain commas, so a plain QString::split(',') would misalign output indices.
static QStringList parseCsvLine(const QByteArray &line)
{
    QList<QByteArray> fields;
    QByteArray cur;
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const char c = line.at(i);
        if (c == '"') {
            if (quoted && i + 1 < line.size() && line.at(i + 1) == '"') {
                cur.append('"');
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (c == ',' && !quoted) {
            fields.append(cur);
            cur.clear();
        } else {
            cur.append(c);
        }
    }
    fields.append(cur);
    QStringList out;
    out.reserve(fields.size());
    for (const QByteArray &f : fields) out << QString::fromUtf8(f).trimmed();
    return out;
}

static QString csvField(const QStringList &fields, const QMap<QString, int> &cols,
                        const QString &name, const QString &fallback = QString())
{
    const int i = cols.value(name, -1);
    if (i >= 0 && i < fields.size() && !fields.at(i).isEmpty()) return fields.at(i);
    return fallback;
}

void BirdNetEngine::loadLabels()
{
    m_labelsLoaded = false;
    m_labelsLocal.clear(); m_labelsEn.clear();
    m_sciToLocal.clear(); m_sciToEn.clear(); m_sciToTaxon.clear();
    m_orderedSci.clear();
    // The journal hides non-bird rows from the same taxonomy map. Publish the
    // cleared/updated map so an old journal never keeps a stale bird filter.
    const auto publishTaxonomy = [this]() { emit taxonomyChanged(); };
    publishTaxonomy();

    const QString path = labelsCsvPath();
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;

    const QStringList header = parseCsvLine(f.readLine().trimmed());
    QMap<QString, int> cols;
    for (int i = 0; i < header.size(); ++i) cols[header.at(i)] = i;
    if (!cols.contains(QStringLiteral("scientific_name"))) {
        qWarning() << "[birdnet] Labels.csv has no scientific_name column";
        return;
    }

    QString enCol = cols.contains(QStringLiteral("common_name_en"))
                    ? QStringLiteral("common_name_en") : QStringLiteral("common_name");
    QString lang = m_uiLocale == QStringLiteral("en_us")
                   ? QStringLiteral("en") : m_uiLocale;
    QString localCol = lang == QStringLiteral("en")
                       ? enCol : QStringLiteral("common_name_") + lang;
    if (!cols.contains(localCol) && lang == QStringLiteral("zh"))
        localCol = QStringLiteral("common_name_zh-CN");
    if (!cols.contains(localCol)) localCol = enCol;

    while (!f.atEnd()) {
        const QByteArray raw = f.readLine().trimmed();
        if (raw.isEmpty()) continue;
        const QStringList fields = parseCsvLine(raw);
        const QString sci = csvField(fields, cols, QStringLiteral("scientific_name"));
        if (sci.isEmpty()) continue;
        const QString en = csvField(fields, cols, enCol, sci);
        const QString local = csvField(fields, cols, localCol, en);
        const QString taxon = csvField(fields, cols, QStringLiteral("taxon_group"),
                                       QStringLiteral("Aves"));
        // Row order is the classifier output index — never sort.
        m_orderedSci << sci;
        m_sciToEn[sci] = en;
        m_sciToLocal[sci] = local;
        m_sciToTaxon[sci] = taxon;
        m_labelsEn << sci + QStringLiteral("_") + en;
        m_labelsLocal << sci + QStringLiteral("_") + local;
    }
    if (m_orderedSci.size() != 11725) {
        qWarning() << "[birdnet] invalid label count" << m_orderedSci.size();
        m_orderedSci.clear();
        m_sciToLocal.clear(); m_sciToEn.clear(); m_sciToTaxon.clear();
        m_labelsLocal.clear(); m_labelsEn.clear();
        m_downloadStatus = tr("Labels file is invalid — re-download the model");
        emit downloadStatusChanged();
        publishTaxonomy();
        return;
    }
    m_labelsLoaded = true;
    m_loadedLabelsLocale = m_uiLocale;
    qInfo() << "[birdnet] loaded" << m_orderedSci.size() << "labels (locale"
            << m_uiLocale << "column" << localCol << ")";
    publishTaxonomy();
}

QString BirdNetEngine::audioModelPath() const
{
    const QString dir = modelDir();
    const QStringList names{
        QString::fromUtf8(kModelFileName),
        QStringLiteral("BirdNET+_V3.0_Global_12K_FP16_pruned.tflite")
    };
    for (const QString &name : names) {
        QFileInfo fi(dir + QStringLiteral("/") + name);
        if (!fi.exists() || fi.size() != kDownloads[0].size) continue;
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly) && isTfliteHeader(f.read(8)))
            return fi.absoluteFilePath();
    }
    return QString();
}

void BirdNetEngine::ensureBackend()
{
    if (m_mockTest) {
        qInfo() << "[birdnet] backend=mock (explicit selftest hook)";
        setBackend(QStringLiteral("mock"));
        setGeoStatus(m_geoMode == 0 ? tr("Geomodel off")
                                    : tr("Geomodel inactive in mock backend"));
        return;
    }
#ifdef HAS_LITERT
    // Model load and predict() now happen on the worker thread, so start()
    // returns immediately and QML never blocks on LiteRT.
    if (m_backend == QStringLiteral("litert") || m_backendInitializing) return;
    requestBackendInit();
#else
    qWarning() << "[birdnet] build has no native inference runtime; "
                  "set [selftest] mockBackend=true only for plumbing tests";
    setBackend(QStringLiteral("unavailable"));
#endif
}

void BirdNetEngine::start()
{
    m_fileAnalysis = false;
    if (m_fileAnalysisGeoOverride) {
        m_fileAnalysisGeoOverride = false;
        emit listeningChanged();
    }
    checkModel();
    if (!m_modelReady) {
        m_downloadStatus = tr("Download the BirdNET model first");
        emit downloadStatusChanged();
        return;
    }
    ensureBackend();
    setCaptureError(QString());
    if (m_audio) {
        m_audio->start();
        if (!m_audio->isRunning()) return;
    }
    m_listening = true;
    emit listeningChanged();
}

void BirdNetEngine::prepareFileAnalysis(bool overrideGeo)
{
    // File analysis feeds chunks through AudioCapture::feedFileBuffer(). The
    // microphone must be stopped, but the engine still has to accept chunks.
    checkModel();
    if (!m_modelReady) {
        m_downloadStatus = tr("Download the BirdNET model first");
        emit downloadStatusChanged();
        return;
    }
    if (m_audio) m_audio->stop();
    m_fileAnalysis = true;
    m_fileAnalysisGeoOverride = overrideGeo;
    m_listening = false;
    ensureBackend();
    setCaptureError(QString());
    emit listeningChanged();
}

void BirdNetEngine::stop()
{
    if (m_audio) m_audio->stop();
    m_fileAnalysis = false;
    if (m_fileAnalysisGeoOverride) m_fileAnalysisGeoOverride = false;
    m_listening = false;
#ifdef HAS_LITERT
    // An in-flight result is ignored via m_listening; only the bounded
    // pending slot is discarded so a later start() begins with fresh audio.
    m_pendingValid = false;
    m_pendingChunk.clear();
#endif
    emit listeningChanged();
}

void BirdNetEngine::setPosition(double lat, double lon)
{
    m_lat = lat; m_lon = lon; m_hasFix = true;
    emit positionChanged();
    scheduleGeoUpdate();
}

void BirdNetEngine::setUseDate(bool v) { if (m_useDate != v) { m_useDate = v; QSettings().setValue(QStringLiteral("useDate"), v); emit useDateChanged(); scheduleGeoUpdate(); } }
void BirdNetEngine::setUseLocation(bool v) { if (m_useLocation != v) { m_useLocation = v; QSettings().setValue(QStringLiteral("useLocation"), v); emit useLocationChanged(); scheduleGeoUpdate(); } }
void BirdNetEngine::setOnlyBirds(bool v) { if (m_onlyBirds != v) { m_onlyBirds = v; QSettings().setValue(QStringLiteral("onlyBirds"), v); emit onlyBirdsChanged(); } }

bool BirdNetEngine::isBird(const QString &sciName) const
{
    return m_sciToTaxon.value(sciName, QStringLiteral("Aves")) == QStringLiteral("Aves");
}

QStringList BirdNetEngine::birdSpecies() const
{
    QStringList out;
    for (auto it = m_sciToTaxon.constBegin(); it != m_sciToTaxon.constEnd(); ++it) {
        if (it.value() == QStringLiteral("Aves")) out << it.key();
    }
    return out;
}
void BirdNetEngine::setThreshold(float v) { v = qBound(0.05f, v, 0.95f); if (!qFuzzyCompare(m_threshold, v)) { m_threshold = v; QSettings().setValue(QStringLiteral("threshold"), v); emit thresholdChanged(); } }
void BirdNetEngine::setSensitivity(float v) { v = qBound(0.5f, v, 1.5f); if (!qFuzzyCompare(m_sensitivity, v)) { m_sensitivity = v; QSettings().setValue(QStringLiteral("sensitivity"), v); emit sensitivityChanged(); } }
void BirdNetEngine::setMetaExtended(bool v) { if (m_metaExtended != v) { m_metaExtended = v; QSettings().setValue(QStringLiteral("metaExtended"), v); emit metaExtendedChanged(); } }
void BirdNetEngine::setMetaInfluence(float v) { v = qBound(0.0f, v, 1.0f); if (!qFuzzyCompare(m_metaInfluence, v)) { m_metaInfluence = v; QSettings().setValue(QStringLiteral("metaInfluence"), v); emit metaInfluenceChanged(); } }
void BirdNetEngine::setManualUse(bool v) { if (m_manualUse != v) { m_manualUse = v; QSettings().setValue(QStringLiteral("manualUse"), v); emit manualUseChanged(); scheduleGeoUpdate(); } }
void BirdNetEngine::setManualLat(double v) { v = qBound(-90.0, v, 90.0); if (!qFuzzyCompare(m_manualLat, v)) { m_manualLat = v; QSettings().setValue(QStringLiteral("manualLat"), v); emit manualUseChanged(); scheduleGeoUpdate(); } }
void BirdNetEngine::setManualLon(double v) { v = qBound(-180.0, v, 180.0); if (!qFuzzyCompare(m_manualLon, v)) { m_manualLon = v; QSettings().setValue(QStringLiteral("manualLon"), v); emit manualUseChanged(); scheduleGeoUpdate(); } }
void BirdNetEngine::setGeoMode(int mode)
{
    mode = qBound(0, mode, 2);
    if (m_geoMode == mode) return;
    const bool wasEnabled = m_geoMode != 0;
    if (mode != 0) {
        m_geoFilterMode = mode; // remember strength while switched off
        QSettings().setValue(QStringLiteral("geoFilterMode"), mode);
    }
    m_geoMode = mode;
    QSettings().setValue(QStringLiteral("geoMode"), mode);
    emit geoModeChanged();
    if (wasEnabled != (mode != 0)) emit geoFilterEnabledChanged();
    if (mode == 0) {
        m_geoTimer.stop();
        m_geoScores.clear();
        setGeoStatus(tr("Geomodel off"));
    } else {
        setGeoStatus(tr("Geomodel loading…"));
        requestGeoInit();
        scheduleGeoUpdate();
    }
}

void BirdNetEngine::setGeoFilterEnabled(bool enabled)
{
    if ((m_geoMode != 0) == enabled) return;
    if (enabled) {
        setGeoMode(m_geoFilterMode > 0 ? m_geoFilterMode : 1);
    } else {
        if (m_geoMode > 0) m_geoFilterMode = m_geoMode;
        setGeoMode(0);
    }
}
void BirdNetEngine::setSaveDetections(bool v) { if (m_saveDetections != v) { m_saveDetections = v; QSettings().setValue(QStringLiteral("saveDetections"), v); emit saveDetectionsChanged(); } }

QString BirdNetEngine::confidenceColor(double c) const
{
    if (c >= 0.75) return QStringLiteral("#4CAF50"); // green — high
    if (c >= 0.40) return QStringLiteral("#FFC107"); // amber — medium
    return QStringLiteral("#FF5722");                // deep orange — low
}

QString BirdNetEngine::confidenceLabel(double c) const
{
    if (c >= 0.75) return tr("High");
    if (c >= 0.40) return tr("Medium");
    return tr("Low");
}

QString BirdNetEngine::scientificOf(const QString &label) const
{
    int us = label.indexOf('_');
    return us > 0 ? label.left(us) : label;
}

QString BirdNetEngine::englishOf(const QString &label) const
{
    int us = label.indexOf('_');
    return us > 0 ? label.mid(us + 1) : QString();
}

QString BirdNetEngine::localOf(const QString &label) const
{
    QString sci = scientificOf(label);
    if (m_sciToLocal.contains(sci)) return m_sciToLocal[sci];
    return englishOf(label);
}

QString BirdNetEngine::taxonGroup(const QString &sciName) const
{
    return m_sciToTaxon.value(sciName, QStringLiteral("Aves"));
}

QString BirdNetEngine::macaulayUrl(const QString &sciName) const
{
    // Free, no-key deep link into the Macaulay Library catalogue for this taxon.
    // Image itself is fetched from Wikimedia Commons (free API); this URL is
    // shown as "View in Macaulay Library" attribution per the request.
    return QStringLiteral("https://media.ebird.org/catalog?taxonCode=%1&mediaType=p&sort=rating_rank_desc")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(sciName)));
}

QString BirdNetEngine::fileUrl(const QString &path) const
{
    if (path.isEmpty()) return QString();
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

void BirdNetEngine::setCurrentDetection(const QString &sci, const QString &local,
                                        const QString &en, double conf,
                                        const QString &timestamp)
{
    m_currentSci = sci;
    m_currentLocal = local;
    m_currentEn = en;
    m_currentConfidence = conf;
    m_currentTimestamp = timestamp;
    m_currentLastSeenMs = QDateTime::currentMSecsSinceEpoch();
    m_currentElapsedMs = 0;
    emit currentElapsedChanged();
    m_challengerSci.clear();
    m_challengerLocal.clear();
    m_challengerEn.clear();
    m_challengerTimestamp.clear();
    m_challengerConfidence = 0.0;
    m_switchTimer.stop();
    m_expiryTimer.start();
    emit currentDetectionChanged();
    emit currentDetectionUpdated(sci, local, en, conf, timestamp);
}

void BirdNetEngine::clearCurrentDetection()
{
    if (m_currentSci.isEmpty()) return;
    m_currentSci.clear();
    m_currentLocal.clear();
    m_currentEn.clear();
    m_currentTimestamp.clear();
    m_currentConfidence = 0.0;
    m_currentLastSeenMs = 0;
    m_currentElapsedMs = 0;
    emit currentElapsedChanged();
    m_challengerSci.clear();
    m_challengerConfidence = 0.0;
    m_switchTimer.stop();
    m_expiryTimer.stop();
    emit currentDetectionChanged();
    emit currentDetectionUpdated(QString(), QString(), QString(), 0.0, QString());
}

void BirdNetEngine::expireCurrentDetection()
{
    clearCurrentDetection();
}

void BirdNetEngine::noteCurrentDetection(const QString &sci, const QString &local,
                                         const QString &en, double conf,
                                         const QString &timestamp)
{
    if (sci.isEmpty()) return;
    // The same species is unambiguously still singing: refresh immediately
    // and cancel any pending switch to a different species.
    if (m_currentSci.isEmpty() || sci == m_currentSci) {
        setCurrentDetection(sci, local, en, conf, timestamp);
        return;
    }

    if (sci == m_challengerSci) {
        // Continuous rival song keeps its lead; restart the three-second
        // qualification window so it cannot be promoted on a stale detection.
        m_challengerLocal = local;
        m_challengerEn = en;
        m_challengerConfidence = conf;
        m_challengerTimestamp = timestamp;
        m_switchTimer.start(kSwitchDelayMs);
        return;
    }

    if (m_challengerSci.isEmpty() || conf > m_challengerConfidence) {
        m_challengerSci = sci;
        m_challengerLocal = local;
        m_challengerEn = en;
        m_challengerConfidence = conf;
        m_challengerTimestamp = timestamp;
        m_switchTimer.start(kSwitchDelayMs);
    }
}

void BirdNetEngine::onSwitchChallengeTimeout()
{
    if (m_challengerSci.isEmpty()) return;
    const QString sci = m_challengerSci;
    const QString local = m_challengerLocal;
    const QString en = m_challengerEn;
    const double conf = m_challengerConfidence;
    const QString timestamp = m_challengerTimestamp;
    setCurrentDetection(sci, local, en, conf, timestamp);
}

void BirdNetEngine::onCurrentExpiryTimeout()
{
    if (m_currentSci.isEmpty()) {
        m_expiryTimer.stop();
        return;
    }
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - m_currentLastSeenMs;
    const int elapsed = int(qBound<qint64>(0, age, kCurrentLifetimeMs));
    if (elapsed != m_currentElapsedMs) {
        m_currentElapsedMs = elapsed;
        emit currentElapsedChanged();
    }
    if (age >= kCurrentLifetimeMs) clearCurrentDetection();
}

void BirdNetEngine::processChunk(const QVector<float> &samples)
{
    // File analysis is an active input source even though the microphone is
    // stopped and the UI must not claim it is "Listening…".
    if (!m_modelReady || !inputActive()) return;
    if (m_saveDetections && samples.size() == kChunkSamples) m_lastChunk = samples;

#ifdef HAS_LITERT
    if (!m_mockTest && m_backendInitializing) {
        // Keep the first chunk so file analysis does not advance past audio
        // that arrived before the model finished loading. Further chunks are
        // dropped; there is only ever one pending slot.
        if (!m_pendingValid) {
            m_pendingChunk = samples;
            m_pendingValid = true;
        } else {
            ++m_droppedChunks;
        }
        return; // no chunkProcessed(): file analysis waits for the model
    }
#endif
    runInference(samples);
}

static bool writeDetectionWav(const QString &path, const QVector<float> &mono)
{
    // Canonical 44-byte PCM16 mono 32 kHz (mirrors AudioCapture::feedFileBuffer).
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    const quint32 n = quint32(mono.size());
    const quint32 dataBytes = n * 2;
    QByteArray h;
    h.append("RIFF", 4);
    auto put32 = [&](quint32 v) {
        h.append(char(v & 0xff)); h.append(char((v >> 8) & 0xff));
        h.append(char((v >> 16) & 0xff)); h.append(char((v >> 24) & 0xff));
    };
    auto put16 = [&](quint16 v) {
        h.append(char(v & 0xff)); h.append(char((v >> 8) & 0xff));
    };
    put32(36 + dataBytes);
    h.append("WAVE", 4);
    h.append("fmt ", 4); put32(16); put16(1); put16(1); put32(32000);
    put32(32000 * 2); put16(2); put16(16);
    h.append("data", 4); put32(dataBytes);
    f.write(h);
    for (float s : mono) {
        qint16 v = qint16(qBound(-1.0f, s, 1.0f) * 32767.0f);
        f.putChar(char(v & 0xff));
        f.putChar(char((v >> 8) & 0xff));
    }
    return true;
}

void BirdNetEngine::saveDetectionAudio(const QString &sciName)
{
    if (m_lastChunk.size() != kChunkSamples) return;
    // SailJail: recordings live under Documents only, never Music.
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                 + QStringLiteral("/harbour-fogelit/recordings");
    QDir().mkpath(dir);
    QString safe;
    safe.reserve(qMin(sciName.size(), 80));
    for (QChar c : sciName) {
        if (safe.size() >= 80) break;
        safe.append(c.isLetterOrNumber() ? c : QChar('_'));
    }
    if (safe.isEmpty()) safe = QStringLiteral("unknown");
    QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    writeDetectionWav(dir + QStringLiteral("/") + safe + QStringLiteral("_") + ts
                      + QStringLiteral(".wav"), m_lastChunk);
}

void BirdNetEngine::runInference(const QVector<float> &samples)
{
    if (m_mockTest) {
        setBackend(QStringLiteral("mock"));
        emitScored(mockInference(samples));
        emit chunkProcessed();
        return;
    }
#ifdef HAS_LITERT
    if (m_backend == QStringLiteral("litert")) {
        dispatchChunk(samples);
        return; // native path emits chunkProcessed when scores come back
    }
#endif
    // Never fabricate detections on a real device. Silent mock fallback is
    // disabled; only the explicit selftest hook above can produce mock scores.
    qWarning() << "[birdnet] dropping chunk: inference backend unavailable";
    setBackend(QStringLiteral("unavailable"));
    emit chunkProcessed();
}

void BirdNetEngine::emitScored(QMap<QString, double> scored)
{
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    QString ts = QDateTime::currentDateTime().toString(Qt::ISODate);
    for (auto it = scored.begin(); it != scored.end(); ++it) {
        const QString sci = it.key();
        // V3 recognises insects, mammals, geophony, etc. Hide them before any
        // UI/journal work when the user asked for birds only.
        if (m_onlyBirds && !isBird(sci)) continue;
        double conf = it.value();
        // Sensitivity shaping is applied exactly once, here. Backends
        // (native LiteRT) return raw V3.0 probabilities.
        conf = 1.0 / (1.0 + exp(-double(m_sensitivity) * 6.0 * (conf - 0.5)));
        conf = applyGeoPrior(sci, conf);
        if (conf < m_threshold) continue;
        // anti-spam: same species at most every 4 s
        if (m_lastEmit.contains(sci) && now - m_lastEmit[sci] < 4000) continue;
        m_lastEmit[sci] = now;
        QString en = m_sciToEn.value(sci, sci);
        QString local = m_sciToLocal.value(sci, en);
        if (m_saveDetections) saveDetectionAudio(sci);
        // Update the pinned "current" species first. MainPage's live handler
        // skips the current species, so emitting liveDetection before this
        // briefly inserted the bird into "Previously heard" and removed it
        // again in the same tick (visible as a jumping/blank card).
        noteCurrentDetection(sci, local, en, conf, ts);
        emit liveDetection(sci, local, en, conf, ts);
        emit detectionConfirmed(sci, local, en, conf, ts,
                                m_useLocation ? effLat() : 0.0,
                                m_useLocation ? effLon() : 0.0);
    }
}

// --- Offline BirdNET Geomodel V3.0.4 -------------------------------------

QString BirdNetEngine::geoModelPath() const
{
    const QString path = bundledDataPath(QStringLiteral("data/geomodel/")
                                         + QString::fromUtf8(kGeoModelFileName));
    if (!verifyBundledFile(path, kGeoModelBytes, kGeoModelSha256)) return QString();
    return path;
}

QString BirdNetEngine::geoLabelsPath() const
{
    const QString path = bundledDataPath(QStringLiteral("data/geomodel/")
                                         + QString::fromUtf8(kGeoLabelsFileName));
    if (!verifyBundledFile(path, kGeoLabelsBytes, kGeoLabelsSha256)) return QString();
    return path;
}

QString BirdNetEngine::normalizedSciName(const QString &sciName)
{
    QString out;
    out.reserve(sciName.size());
    for (QChar c : sciName) {
        if (c.isLetterOrNumber()) out.append(c.toLower());
    }
    return out;
}

bool BirdNetEngine::loadGeoLabels()
{
    if (m_geoLabelsLoaded) return true;
    const QString path = geoLabelsPath();
    if (path.isEmpty()) {
        setGeoStatus(tr("Geomodel asset failed verification"));
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        setGeoStatus(tr("Geomodel labels cannot be read"));
        return false;
    }
    m_geoIndexBySci.clear();
    int rows = 0;
    while (!f.atEnd()) {
        const QByteArray line = f.readLine().trimmed();
        if (line.isEmpty()) continue;
        const QStringList fields = QString::fromUtf8(line).split(
            QLatin1Char('\t'), QString::KeepEmptyParts);
        if (fields.size() < 2) continue;
        const QString sci = fields.at(1).trimmed();
        const QString key = normalizedSciName(sci);
        if (!key.isEmpty() && !m_geoIndexBySci.contains(key))
            m_geoIndexBySci[key] = rows;
        ++rows;
    }
    if (rows != kGeoClasses || m_geoIndexBySci.size() != kGeoClasses) {
        qWarning() << "[geo] invalid label count" << rows
                   << "unique" << m_geoIndexBySci.size();
        m_geoIndexBySci.clear();
        setGeoStatus(tr("Geomodel labels are invalid"));
        return false;
    }
    m_geoLabelsLoaded = true;
    qInfo() << "[geo] loaded" << rows << "official Geomodel labels";
    return true;
}

void BirdNetEngine::setGeoStatus(const QString &status)
{
    if (m_geoStatus == status) return;
    m_geoStatus = status;
    emit geoStatusChanged();
}

int BirdNetEngine::currentGeoWeek() const
{
    if (!m_useDate) return 0; // official week=0 means all-week maximum
    const int week = QDate::currentDate().weekNumber();
    return qBound(1, week, 48);
}

bool BirdNetEngine::hasEffectivePosition() const
{
    return m_manualUse || m_hasFix;
}

bool BirdNetEngine::geoActive() const
{
    return m_geoReady && m_geoMode != 0 && !m_geoScores.isEmpty()
           && hasEffectivePosition();
}

void BirdNetEngine::scheduleGeoUpdate()
{
    if (m_geoMode == 0 || !m_geoReady) return;
    if (!hasEffectivePosition()) {
        m_geoTimer.stop();
        m_geoScores.clear();
        setGeoStatus(tr("Geomodel needs a position"));
        return;
    }
    m_geoTimer.start();
}

void BirdNetEngine::requestGeoInit()
{
    if (m_geoMode == 0) {
        setGeoStatus(tr("Geomodel off"));
        return;
    }
    if (m_mockTest) {
        setGeoStatus(tr("Geomodel inactive in mock backend"));
        return;
    }
#ifdef HAS_LITERT
    if (m_geoReady || m_geoInitPending || !m_modelReady) return;
    if (!loadGeoLabels()) return;
    const QString model = geoModelPath();
    if (model.isEmpty()) {
        setGeoStatus(tr("Geomodel asset failed verification"));
        return;
    }
    if (!m_inferWorker || !m_inferThread) return;

    m_geoInitPending = true;
    ++m_geoGeneration;
    m_geoRequestCounter = 0;
    m_geoPendingRequest = 0;
    m_geoScores.clear();
    setGeoStatus(tr("Geomodel loading…"));
    qInfo() << "[geo] initializing bundled Geomodel on worker thread:" << model;
    QMetaObject::invokeMethod(m_inferWorker, "initializeGeomodel",
                              Qt::QueuedConnection,
                              Q_ARG(QString, model),
                              Q_ARG(quint64, m_geoGeneration));
#else
    setGeoStatus(tr("Geomodel unavailable (no native runtime)"));
#endif
}

void BirdNetEngine::requestGeomodelUpdate()
{
    if (m_geoMode == 0 || !m_geoReady) return;
    if (!hasEffectivePosition()) {
        m_geoScores.clear();
        setGeoStatus(tr("Geomodel needs a position"));
        return;
    }
#ifdef HAS_LITERT
    if (!m_inferWorker || !m_inferThread) return;
    ++m_geoRequestCounter;
    m_geoPendingRequest = m_geoRequestCounter;
    m_lastGeoWeek = currentGeoWeek();
    const double lat = effLat();
    const double lon = effLon();
    QMetaObject::invokeMethod(m_inferWorker, "predictGeomodel",
                              Qt::QueuedConnection,
                              Q_ARG(double, lat),
                              Q_ARG(double, lon),
                              Q_ARG(double, double(m_lastGeoWeek)),
                              Q_ARG(quint64, m_geoPendingRequest),
                              Q_ARG(quint64, m_geoGeneration));
#endif
}

double BirdNetEngine::applyGeoPrior(const QString &sciName, double conf) const
{
    // Uploaded recordings have no trustworthy place/time, so their analysis
    // bypasses the location/season prior even when it is on for live audio.
    if (m_fileAnalysisGeoOverride || !geoActive()) return conf;
    // Acoustic classes for vehicles/music/geophony have no biological range.
    const QString taxon = m_sciToTaxon.value(sciName, QStringLiteral("Aves"));
    if (taxon == QStringLiteral("Anthropogenic")
            || taxon == QStringLiteral("Music")
            || taxon == QStringLiteral("Geophony")) {
        return conf;
    }

    const int index = m_geoIndexBySci.value(normalizedSciName(sciName), -1);
    if (index < 0 || index >= m_geoScores.size()) return conf;
    const double p = qBound(0.0, double(m_geoScores.at(index)), 1.0);

    if (m_geoMode == 2) { // Strict: official 0.15 plausibility threshold
        return p < 0.15 ? 0.0 : conf;
    }

    // Balanced: drop only very implausible weak candidates and gently
    // re-rank the rest. Strong acoustic evidence is never removed outright.
    if (p < 0.03 && conf < 0.85) return 0.0;
    double weight = 0.30 + 0.70 * qMin(1.0, p / 0.35);
    if (conf >= 0.85) weight = qMax(weight, 0.85);
    const double strength = qBound(0.0, double(m_metaInfluence), 1.0);
    weight = 1.0 - strength * (1.0 - weight);
    return conf * weight;
}

#ifdef HAS_LITERT
void BirdNetEngine::requestBackendInit()
{
    if (m_backendInitializing || m_backend == QStringLiteral("litert")) return;
    if (!m_inferWorker || !m_inferThread) return;
    const QString path = audioModelPath();
    if (path.isEmpty() || m_orderedSci.isEmpty()) {
        qWarning() << "[birdnet] cannot init LiteRT: model or labels missing";
        setBackend(QStringLiteral("unavailable"));
        return;
    }

    ++m_generation;
    m_requestCounter = 0;
    m_inFlight = false;
    m_inFlightRequest = 0;
    m_pendingValid = false;
    m_pendingChunk.clear();
    m_backendInitializing = true;
    setBackend(QStringLiteral("unavailable"));

    qInfo() << "[birdnet] initializing LiteRT on worker thread (model" << path
            << "labels" << m_orderedSci.size() << ")";
    QMetaObject::invokeMethod(m_inferWorker, "initialize", Qt::QueuedConnection,
                              Q_ARG(QString, path),
                              Q_ARG(int, kChunkSamples),
                              Q_ARG(quint64, m_generation));
    if (m_geoMode != 0) requestGeoInit();
}

void BirdNetEngine::dispatchChunk(const QVector<float> &samples)
{
    if (m_backendInitializing) {
        // processChunk() normally handles this; keep the guard for direct
        // calls from file analysis during start-up.
        if (!m_pendingValid) {
            m_pendingChunk = samples;
            m_pendingValid = true;
        } else {
            ++m_droppedChunks;
        }
        return;
    }
    if (m_backend != QStringLiteral("litert") || !m_inferWorker) return;

    if (m_inFlight) {
        // One in-flight + one pending slot. Overwriting the pending chunk
        // bounds latency and memory no matter how slow inference becomes.
        m_pendingChunk = samples;
        m_pendingValid = true;
        ++m_droppedChunks;
        qInfo() << "[perf] dropped chunk (worker busy)"
                << "dropped" << m_droppedChunks
                << "rssKB" << currentRssKb();
        return;
    }
    sendChunkToWorker(samples);
}

void BirdNetEngine::sendChunkToWorker(const QVector<float> &samples)
{
    if (!m_inferWorker || samples.size() != kChunkSamples) return;
    ++m_requestCounter;
    m_inFlight = true;
    m_inFlightRequest = m_requestCounter;
    QMetaObject::invokeMethod(m_inferWorker, "predict", Qt::QueuedConnection,
                              Q_ARG(QVector<float>, samples),
                              Q_ARG(quint64, m_inFlightRequest),
                              Q_ARG(quint64, m_generation));
}

void BirdNetEngine::onWorkerInitialized(bool ok, const QString &error,
                                        int inputSamples, int outputClasses,
                                        const QString &runtimeVersion,
                                        quint64 generation)
{
    if (generation != m_generation || !m_modelReady) return;
    m_backendInitializing = false;

    if (!ok || outputClasses != m_orderedSci.size()) {
        qWarning() << "[birdnet] LiteRT init failed:" << error
                   << "classes" << outputClasses << "labels" << m_orderedSci.size();
        setBackend(QStringLiteral("unavailable"));
        m_pendingValid = false;
        m_pendingChunk.clear();
        emit chunkProcessed(); // unblock paced file analysis
        return;
    }

    qInfo() << "BirdNET LiteRT ready (worker):" << audioModelPath()
            << "input" << inputSamples << "classes" << outputClasses
            << "labels" << m_orderedSci.size() << runtimeVersion;
    setBackend(QStringLiteral("litert"));

    if (m_pendingValid && inputActive()) {
        const QVector<float> pending = m_pendingChunk;
        m_pendingValid = false;
        m_pendingChunk.clear();
        sendChunkToWorker(pending);
    }
}

void BirdNetEngine::onWorkerScores(const QVector<float> &scores,
                                   quint64 requestId, quint64 generation,
                                   const QString &error)
{
    if (generation != m_generation) return; // result from a previous init
    if (requestId != m_inFlightRequest) {
        qWarning() << "[birdnet] ignoring stale inference result" << requestId
                   << "expected" << m_inFlightRequest;
        return;
    }

    m_inFlight = false;
    m_inFlightRequest = 0;

    if (!inputActive()) {
        m_pendingValid = false;
        m_pendingChunk.clear();
        emit chunkProcessed();
        return;
    }

    if (!error.isEmpty()) {
        qWarning() << "[birdnet] LiteRT predict failed:" << error;
        setBackend(QStringLiteral("unavailable"));
        m_pendingValid = false;
        m_pendingChunk.clear();
        emit chunkProcessed();
        return;
    }

    ++m_processedChunks;
    // V3.0 'predictions' already has sigmoid applied in-graph. Do not apply
    // softmax or a second sigmoid; scores are independent multi-label probs.
    QMap<QString, double> detected;
    for (int i = 0; i < scores.size() && i < m_orderedSci.size(); ++i) {
        const double prob = qBound(0.0, double(scores.at(i)), 1.0);
        if (prob >= 0.03) // pre-filter; emitScored applies user threshold
            detected[m_orderedSci.at(i)] = prob;
    }
    emitScored(detected);
    emit chunkProcessed();

    if (m_pendingValid && m_backend == QStringLiteral("litert") && inputActive()) {
        const QVector<float> pending = m_pendingChunk;
        m_pendingValid = false;
        m_pendingChunk.clear();
        sendChunkToWorker(pending);
    }
}

void BirdNetEngine::onWorkerTiming(const QString &phase, qint64 elapsedMs)
{
    if (phase == QStringLiteral("predict")) m_lastPredictMs = elapsedMs;
    qInfo() << "[perf]" << phase << elapsedMs << "ms"
            << "inFlight" << m_inFlight
            << "pending" << m_pendingValid
            << "processed" << m_processedChunks
            << "dropped" << m_droppedChunks
            << "rssKB" << currentRssKb();
}

void BirdNetEngine::onGeoInitialized(bool ok, const QString &error,
                                     int outputClasses, quint64 generation)
{
    if (generation != m_geoGeneration) return;
    m_geoInitPending = false;
    if (m_geoMode == 0) {
        m_geoReady = false;
        m_geoScores.clear();
        m_weekTimer.stop();
        setGeoStatus(tr("Geomodel off"));
        return;
    }
    if (m_mockTest) {
        m_geoReady = false;
        m_weekTimer.stop();
        setGeoStatus(tr("Geomodel inactive in mock backend"));
        return;
    }
    if (!ok || outputClasses != kGeoClasses) {
        m_geoReady = false;
        m_geoScores.clear();
        m_weekTimer.stop();
        qWarning() << "[geo] init failed:" << error
                   << "classes" << outputClasses;
        setGeoStatus(tr("Geomodel unavailable: %1").arg(error));
        return;
    }
    m_geoReady = true;
    qInfo() << "[geo] ready with" << outputClasses << "taxa";
    if (!hasEffectivePosition()) {
        m_geoScores.clear();
        setGeoStatus(tr("Geomodel needs a position"));
        return;
    }
    m_lastGeoWeek = currentGeoWeek();
    m_weekTimer.start();
    requestGeomodelUpdate();
}

void BirdNetEngine::onGeoScoresReady(const QVector<float> &scores,
                                     quint64 requestId, quint64 generation,
                                     const QString &error)
{
    if (generation != m_geoGeneration) return;
    if (requestId != m_geoPendingRequest) return;
    m_geoPendingRequest = 0;
    if (!error.isEmpty() || scores.size() != kGeoClasses) {
        m_geoScores.clear();
        qWarning() << "[geo] predict failed:" << error
                   << "scores" << scores.size();
        setGeoStatus(tr("Geomodel inference failed"));
        return;
    }
    m_geoScores = scores;
    setGeoStatus(m_geoMode == 2
                     ? tr("Geomodel strict — local prior active")
                     : tr("Geomodel balanced — local prior active"));
}

qint64 BirdNetEngine::currentRssKb()
{
    QFile f(QStringLiteral("/proc/self/status"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return -1;
    while (!f.atEnd()) {
        const QByteArray line = f.readLine();
        if (line.startsWith("VmRSS:")) {
            const QList<QByteArray> parts = line.split(' ');
            for (const QByteArray &p : parts) {
                bool ok = false;
                const qint64 kb = p.toLongLong(&ok);
                if (ok) return kb;
            }
        }
    }
    return -1;
}
#endif

QMap<QString, double> BirdNetEngine::mockInference(const QVector<float> &samples)
{
    // Energy-based placeholder used only by the explicit selftest hook.
    // Emits 1-2 plausible species so the fade/stack UI can be exercised.
    // Heuristic: RMS energy -> confidence; chunk index rotates species to
    // simulate changing songs + occasional simultaneous species.
    double sum = 0;
    for (float f : samples) sum += double(f) * double(f);
    double rms = samples.isEmpty() ? 0 : sqrt(sum / samples.size());
    QMap<QString, double> out;
    if (rms < 0.005) return out; // silence -> nothing (lets cards fade)
    static int call = 0; ++call;
    // A few northern-European defaults present in the V3.0 label set
    if (!m_sciToEn.isEmpty()) {
        // pick deterministic-but-varying entries from the real label list
        QStringList scis = m_sciToEn.keys();
        QString a = scis.at((call * 37) % scis.size());
        out[a] = qMin(0.95, 0.35 + rms * 8.0);
        if (call % 3 == 0 && scis.size() > 1) {
            QString b = scis.at((call * 91 + 7) % scis.size());
            if (b != a) out[b] = qMin(0.9, 0.30 + rms * 6.0);
        }
    } else {
        out[QStringLiteral("Erithacus rubecula")] = qMin(0.9, 0.4 + rms * 8);
        if (call % 3 == 0) out[QStringLiteral("Parus major")] = 0.55;
    }
    return out;
}


#include "inferenceworker.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QSettings>
#include <QThread>

#ifdef HAS_LITERT
#include "litertbackend.h"
#endif

InferenceWorker::InferenceWorker(QObject *parent) : QObject(parent) {}

InferenceWorker::~InferenceWorker()
{
#ifdef HAS_LITERT
    delete m_litert;
    m_litert = nullptr;
    delete m_geo;
    m_geo = nullptr;
#endif
}

void InferenceWorker::handBackTo(QObject *targetThread)
{
    if (QThread *target = qobject_cast<QThread *>(targetThread))
        moveToThread(target);
}

void InferenceWorker::initialize(const QString &modelPath, int inputSamples,
                                 quint64 generation)
{
#ifdef HAS_LITERT
    QElapsedTimer timer;
    timer.start();
    qInfo() << "[perf] initialize on thread"
            << QThread::currentThread()->objectName()
            << QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16);

    if (m_litert && m_litert->ready() && m_modelPath == modelPath
            && m_inputSamples == inputSamples) {
        emit timing(QStringLiteral("init-cached"), timer.elapsed());
        emit initialized(true, QString(),
                         static_cast<int>(m_litert->inputSamples()),
                         static_cast<int>(m_litert->outputClasses()),
                         QString::fromStdString(m_litert->runtimeVersion()),
                         generation);
        return;
    }

    delete m_litert;
    m_litert = nullptr;
    m_modelPath.clear();
    m_inputSamples = 0;

    if (modelPath.isEmpty() || inputSamples <= 0) {
        emit initialized(false, QStringLiteral("empty model path or input size"),
                         0, 0, QString(), generation);
        return;
    }

    int threads = QSettings()
                      .value(QStringLiteral("inferenceThreads"), 1)
                      .toInt();
    threads = qBound(1, threads, 4);
    qInfo() << "[perf] LiteRT CPU threads" << threads;

    m_litert = new BirdNetLiteRt();
    std::string error;
    const bool ok = m_litert->initialize(
        modelPath.toStdString(), static_cast<std::size_t>(inputSamples),
        &error, threads);
    emit timing(QStringLiteral("initialize"), timer.elapsed());

    if (!ok) {
        delete m_litert;
        m_litert = nullptr;
        emit initialized(false, QString::fromStdString(error), 0, 0,
                         QString(), generation);
        return;
    }

    m_modelPath = modelPath;
    m_inputSamples = inputSamples;
    emit initialized(true, QString(),
                     static_cast<int>(m_litert->inputSamples()),
                     static_cast<int>(m_litert->outputClasses()),
                     QString::fromStdString(m_litert->runtimeVersion()),
                     generation);
#else
    Q_UNUSED(modelPath)
    Q_UNUSED(inputSamples)
    emit initialized(false, QStringLiteral("native runtime not compiled"),
                     0, 0, QString(), generation);
#endif
}

void InferenceWorker::predict(const QVector<float> &samples, quint64 requestId,
                              quint64 generation)
{
#ifdef HAS_LITERT
    if (!m_litert || !m_litert->ready()) {
        emit scoresReady(QVector<float>(), requestId, generation,
                         QStringLiteral("LiteRT runtime is not initialised"));
        return;
    }
    if (samples.size() != m_inputSamples) {
        emit scoresReady(QVector<float>(), requestId, generation,
                         QStringLiteral("chunk size %1, expected %2")
                             .arg(samples.size()).arg(m_inputSamples));
        return;
    }

    // Explicit test hook: simulate a slow CPU without changing the shipped
    // runtime. The engine's single-pending-slot backpressure must keep the UI
    // responsive even at multi-second inference times.
    const int delayMs = QSettings()
                            .value(QStringLiteral("selftest/inferenceDelayMs"), 0)
                            .toInt();
    if (delayMs > 0) {
        qInfo() << "[perf] selftest inference delay" << delayMs << "ms";
        QThread::msleep(static_cast<unsigned long>(delayMs));
    }

    QElapsedTimer timer;
    timer.start();
    qInfo() << "[perf] predict on thread"
            << QThread::currentThread()->objectName()
            << QString::number(reinterpret_cast<quintptr>(QThread::currentThread()), 16);
    std::string error;
    const std::vector<float> result = m_litert->predict(
        samples.constData(), static_cast<std::size_t>(samples.size()), &error);
    const qint64 elapsed = timer.elapsed();
    emit timing(QStringLiteral("predict"), elapsed);

    QVector<float> out;
    out.reserve(static_cast<int>(result.size()));
    for (float v : result) out.append(v);
    emit scoresReady(out, requestId, generation,
                     error.empty() ? QString() : QString::fromStdString(error));
#else
    Q_UNUSED(samples)
    emit scoresReady(QVector<float>(), requestId, generation,
                     QStringLiteral("native runtime not compiled"));
#endif
}

void InferenceWorker::initializeGeomodel(const QString &modelPath,
                                         quint64 generation)
{
#ifdef HAS_LITERT
    QElapsedTimer timer;
    timer.start();

    if (m_geo && m_geo->ready() && m_geoPath == modelPath) {
        emit timing(QStringLiteral("geo-init-cached"), timer.elapsed());
        emit geoInitialized(true, QString(),
                            static_cast<int>(m_geo->outputClasses()), generation);
        return;
    }

    delete m_geo;
    m_geo = nullptr;
    m_geoPath.clear();

    if (modelPath.isEmpty()) {
        emit geoInitialized(false, QStringLiteral("empty Geomodel path"),
                            0, generation);
        return;
    }

    int threads = QSettings()
                      .value(QStringLiteral("inferenceThreads"), 1)
                      .toInt();
    threads = qBound(1, threads, 4);

    m_geo = new BirdNetLiteRt();
    std::string error;
    // The official Geomodel TFLite export uses FlexErf for GELU. Our own
    // wrapper registers that single kernel instead of the full Flex delegate.
    const bool ok = m_geo->initializeWithFlexErf(
        modelPath.toStdString(), 3, &error, threads);
    emit timing(QStringLiteral("geo-initialize"), timer.elapsed());

    if (!ok || m_geo->outputClasses() != 14082) {
        qWarning() << "[geo] Geomodel init failed:" << QString::fromStdString(error)
                   << "classes" << m_geo->outputClasses();
        delete m_geo;
        m_geo = nullptr;
        emit geoInitialized(false,
                            ok ? QStringLiteral("unexpected Geomodel output count")
                               : QString::fromStdString(error),
                            0, generation);
        return;
    }

    m_geoPath = modelPath;
    emit geoInitialized(true, QString(),
                        static_cast<int>(m_geo->outputClasses()), generation);
#else
    Q_UNUSED(modelPath)
    emit geoInitialized(false, QStringLiteral("native runtime not compiled"),
                        0, generation);
#endif
}

void InferenceWorker::predictGeomodel(double lat, double lon, double week,
                                      quint64 requestId, quint64 generation)
{
#ifdef HAS_LITERT
    if (!m_geo || !m_geo->ready()) {
        emit geoScoresReady(QVector<float>(), requestId, generation,
                            QStringLiteral("Geomodel runtime is not initialised"));
        return;
    }

    QElapsedTimer timer;
    timer.start();
    const float input[3] = {static_cast<float>(lat), static_cast<float>(lon),
                            static_cast<float>(week)};
    std::string error;
    const std::vector<float> result = m_geo->predict(input, 3, &error);
    emit timing(QStringLiteral("geo-predict"), timer.elapsed());

    QVector<float> out;
    out.reserve(static_cast<int>(result.size()));
    for (float v : result) out.append(v);
    emit geoScoresReady(out, requestId, generation,
                        error.empty() ? QString() : QString::fromStdString(error));
#else
    Q_UNUSED(lat)
    Q_UNUSED(lon)
    Q_UNUSED(week)
    emit geoScoresReady(QVector<float>(), requestId, generation,
                        QStringLiteral("native runtime not compiled"));
#endif
}

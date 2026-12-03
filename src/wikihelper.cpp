#include "wikihelper.h"
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QLocale>
#include <QUrlQuery>
#include <QDebug>
#include <QSettings>

WikiHelper::WikiHelper(QObject *parent) : QObject(parent)
{
    m_net = new QNetworkAccessManager(this);
    QSettings settings;
    m_showImages = settings.value(QStringLiteral("showImages"), true).toBool();
    m_onlineLookups = settings.value(QStringLiteral("onlineLookups"), false).toBool();
}

WikiHelper::~WikiHelper()
{
    // Abort before QNetworkAccessManager teardown so no callback runs against
    // a half-destroyed helper during application shutdown.
    ++m_requestId;
    if (m_net) {
        const QList<QNetworkReply *> replies = m_net->findChildren<QNetworkReply *>();
        for (QNetworkReply *reply : replies) reply->abort();
    }
}

void WikiHelper::setOnlineLookups(bool v)
{
    if (m_onlineLookups == v) return;
    m_onlineLookups = v;
    QSettings().setValue(QStringLiteral("onlineLookups"), v);
    emit onlineLookupsChanged();
    if (!v) {
        ++m_requestId;
        for (QNetworkReply *reply : m_net->findChildren<QNetworkReply *>())
            reply->abort();
        m_summary.clear(); m_wikiUrl.clear();
        m_loading = false;
        // Keep locally cached images available offline; drop only remote URLs.
        if (!m_imageUrl.isEmpty() && !QFile::exists(m_imageUrl))
            m_imageUrl.clear();
        emit dataChanged();
    }
}

bool WikiHelper::allowedHttpsHost(const QUrl &url)
{
    if (url.scheme() != QStringLiteral("https")) return false;
    const QString host = url.host().toLower();
    return host == QStringLiteral("wikipedia.org")
        || host.endsWith(QStringLiteral(".wikipedia.org"))
        || host == QStringLiteral("wikimedia.org")
        || host.endsWith(QStringLiteral(".wikimedia.org"));
}

QString WikiHelper::safeImageName(const QString &sciName)
{
    QString safe;
    safe.reserve(qMin(sciName.size(), 96));
    for (QChar c : sciName) {
        if (safe.size() >= 96) break;
        const ushort code = c.unicode();
        const bool ok = (code >= 'a' && code <= 'z')
                     || (code >= 'A' && code <= 'Z')
                     || (code >= '0' && code <= '9')
                     || c == QLatin1Char('_') || c == QLatin1Char('-');
        safe.append(ok ? c : QLatin1Char('_'));
    }
    return safe.isEmpty() ? QStringLiteral("unknown") : safe;
}

void WikiHelper::setShowImages(bool v)
{
    if (m_showImages == v) return;
    m_showImages = v;
    QSettings().setValue(QStringLiteral("showImages"), v);
    emit showImagesChanged();
}

QString WikiHelper::cachedImage(const QString &sciName) const
{
    if (m_cache.contains(sciName)) return m_cache[sciName];
    QString p = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                + QStringLiteral("/images/") + safeImageName(sciName) + QStringLiteral(".jpg");
    return QFile::exists(p) ? p : QString();
}

QString WikiHelper::macaulayUrl(const QString &sciName) const
{
    return QStringLiteral("https://media.ebird.org/catalog?taxonCode=%1&mediaType=p&sort=rating_rank_desc")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(sciName)));
}

void WikiHelper::fetch(const QString &sciName, const QString &commonEn)
{
    m_summary.clear(); m_imageUrl.clear(); m_wikiUrl.clear();
    const QString cached = m_showImages ? cachedImage(sciName) : QString();
    if (!m_onlineLookups) {
        m_loading = false;
        m_imageUrl = cached;
        m_summary = tr("Online lookups are off. Enable them in Settings to load Wikipedia details.");
        emit dataChanged();
        return;
    }

    m_loading = true;
    m_imageUrl = cached;
    emit dataChanged();
    const int requestId = ++m_requestId;
    QString lang = QLocale::system().name().left(2).toLower();
    fetchSummary(commonEn.isEmpty() ? sciName : commonEn, lang, true, requestId);
    if (m_showImages && cached.isEmpty()) fetchImage(sciName, commonEn);
}

void WikiHelper::prefetch(const QString &sciName, const QString &commonLocal,
                          const QString &commonEn, double confidence,
                          const QString &timestamp, double lat, double lon)
{
    Q_UNUSED(commonLocal); Q_UNUSED(timestamp);
    Q_UNUSED(lat); Q_UNUSED(lon);
    // Network access for Wikipedia/Commons is opt-in and off by default.
    if (!m_onlineLookups || !m_showImages || confidence < 0.65) return;
    if (!cachedImage(sciName).isEmpty()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_lastPrefetchMs.contains(sciName)
            && now - m_lastPrefetchMs.value(sciName) < 60000) return;
    m_lastPrefetchMs[sciName] = now;
    fetchImage(sciName, commonEn);
}

void WikiHelper::fetchSummary(const QString &title, const QString &lang,
                              bool fallback, int requestId)
{
    QString l = lang;
    if (l != "en" && l != "fi" && l != "sv" && l != "de" && l != "fr" && l != "es")
        l = QStringLiteral("en");
    QUrl url(QStringLiteral("https://%1.wikipedia.org/api/rest_v1/page/summary/%2")
             .arg(l, QString::fromUtf8(QUrl::toPercentEncoding(title))));
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "harbour-fogelit/0.5.1 (SailfishOS)");
    QNetworkReply *rep = m_net->get(req);
    QTimer *timer = new QTimer(rep);
    timer->setSingleShot(true);
    timer->setInterval(20000);
    connect(timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    timer->start();
    connect(rep, &QNetworkReply::finished, this,
            [this, rep, timer, title, l, fallback, requestId]() {
        timer->stop();
        rep->deleteLater();
        if (requestId != m_requestId || !m_onlineLookups) return;
        if (rep->error() == QNetworkReply::NoError
                && allowedHttpsHost(rep->url())) {
            const QByteArray bytes = rep->read(256 * 1024);
            auto doc = QJsonDocument::fromJson(bytes);
            auto obj = doc.object();
            m_summary = obj.value(QStringLiteral("extract")).toString();
            const QString rawWiki = obj.value(QStringLiteral("content_urls")).toObject()
                                        .value(QStringLiteral("desktop")).toObject()
                                        .value(QStringLiteral("page")).toString();
            const QUrl wiki(rawWiki);
            m_wikiUrl = allowedHttpsHost(wiki)
                        && wiki.host().endsWith(QStringLiteral("wikipedia.org"))
                        ? wiki.toString() : QString();
            QString thumb = obj.value(QStringLiteral("thumbnail")).toObject()
                                .value(QStringLiteral("source")).toString();
            const QUrl thumbUrl(thumb);
            if (allowedHttpsHost(thumbUrl) && m_imageUrl.isEmpty())
                m_imageUrl = thumbUrl.toString();
            m_loading = false;
            emit dataChanged();
        } else if (fallback && l != "en") {
            fetchSummary(title, QStringLiteral("en"), false, requestId);
        } else {
            m_summary = tr("No Wikipedia article found for this species yet.");
            m_loading = false;
            emit dataChanged();
        }
    });
}

void WikiHelper::fetchImage(const QString &sciName, const QString &commonEn)
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                  + QStringLiteral("/images");
    QDir().mkpath(dir);
    QString dest = dir + QStringLiteral("/") + safeImageName(sciName) + QStringLiteral(".jpg");
    if (!m_onlineLookups) return;
    if (m_pendingImages.contains(sciName)) return;
    if (QFile::exists(dest)) {
        m_pendingImages.remove(sciName);
        m_cache[sciName] = dest;
        if (m_imageUrl.isEmpty()) { m_imageUrl = dest; emit dataChanged(); }
        emit imageReady(sciName, dest);
        return;
    }
    m_pendingImages.insert(sciName);
    // Wikimedia Commons free API: file search for the scientific name
    QUrl url(QStringLiteral("https://commons.wikimedia.org/w/api.php"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("action"), QStringLiteral("query"));
    q.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    q.addQueryItem(QStringLiteral("generator"), QStringLiteral("search"));
    q.addQueryItem(QStringLiteral("gsrsearch"),
                   QStringLiteral("filetype:bitmap %1 bird").arg(sciName));
    q.addQueryItem(QStringLiteral("gsrlimit"), QStringLiteral("6"));
    q.addQueryItem(QStringLiteral("prop"), QStringLiteral("imageinfo"));
    q.addQueryItem(QStringLiteral("iiprop"), QStringLiteral("url|size"));
    q.addQueryItem(QStringLiteral("iiurlwidth"), QStringLiteral("640"));
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "harbour-fogelit/0.5.1 (SailfishOS)");
    QNetworkReply *rep = m_net->get(req);
    QTimer *timer = new QTimer(rep);
    timer->setSingleShot(true);
    timer->setInterval(20000);
    connect(timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    timer->start();
    const int requestId = m_requestId;
    connect(rep, &QNetworkReply::finished, this,
            [this, rep, timer, sciName, dest, commonEn, requestId]() {
        timer->stop();
        rep->deleteLater();
        if (!m_onlineLookups || requestId != m_requestId) {
            m_pendingImages.remove(sciName);
            return;
        }
        QString thumb;
        if (rep->error() == QNetworkReply::NoError
                && allowedHttpsHost(rep->url())) {
            auto pages = QJsonDocument::fromJson(rep->read(512 * 1024))
                             .object().value(QStringLiteral("query")).toObject()
                             .value(QStringLiteral("pages")).toObject();
            for (const QString &k : pages.keys()) {
                auto info = pages.value(k).toObject()
                                .value(QStringLiteral("imageinfo")).toArray();
                if (!info.isEmpty()) {
                    auto o = info.first().toObject();
                    const QString candidate = o.value(QStringLiteral("thumburl")).toString();
                    thumb = candidate.isEmpty()
                            ? o.value(QStringLiteral("url")).toString() : candidate;
                    const QString title = pages.value(k).toObject()
                            .value(QStringLiteral("title")).toString().toLower();
                    if (title.contains(QStringLiteral("map")) || title.contains(QStringLiteral("range")))
                        continue;
                    if (allowedHttpsHost(QUrl(thumb))) break;
                    thumb.clear();
                }
            }
        }
        if (thumb.isEmpty()) {
            m_pendingImages.remove(sciName); // stay imageless; Macaulay link still shown
            return;
        }
        QNetworkRequest imageReq{ QUrl(thumb) };
        imageReq.setRawHeader("User-Agent", "harbour-fogelit/0.5.1 (SailfishOS)");
        QNetworkReply *img = m_net->get(imageReq);
        QTimer *imageTimer = new QTimer(img);
        imageTimer->setSingleShot(true);
        imageTimer->setInterval(20000);
        connect(imageTimer, &QTimer::timeout, img, &QNetworkReply::abort);
        imageTimer->start();
        connect(img, &QNetworkReply::finished, this,
                [this, img, imageTimer, dest, sciName, requestId]() {
            imageTimer->stop();
            img->deleteLater();
            m_pendingImages.remove(sciName);
            if (img->error() != QNetworkReply::NoError
                    || !allowedHttpsHost(img->url())
                    || !m_onlineLookups || requestId != m_requestId) return;
            const QByteArray bytes = img->read(2 * 1024 * 1024 + 1);
            const bool jpeg = bytes.startsWith("\xff\xd8\xff");
            const bool png = bytes.startsWith("\x89PNG\r\n\x1a\n");
            if (bytes.isEmpty() || bytes.size() > 2 * 1024 * 1024 || (!jpeg && !png))
                return;
            QSaveFile f(dest);
            if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit()) {
                m_cache[sciName] = dest;
                if (m_imageUrl.isEmpty()) { m_imageUrl = dest; }
                emit dataChanged();
                emit imageReady(sciName, dest);
            }
        });
        Q_UNUSED(commonEn);
    });
}

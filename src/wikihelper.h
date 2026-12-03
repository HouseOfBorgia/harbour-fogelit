#ifndef WIKIHELPER_H
#define WIKIHELPER_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QMap>
#include <QSet>

/*
 * WikiHelper
 *
 * On tapping a journal entry (or a live card):
 *  - fetches the Wikipedia synopsis (REST summary API) in the phone
 *    language, falling back to English
 *  - fetches a free bird image from Wikimedia Commons (free API),
  *    cached in ~/.local/share/harbour-fogelit/images/
 *  - exposes the Macaulay Library catalogue URL for attribution
 *    ("View in Macaulay Library") — Macaulay itself needs an eBird
 *    API key, so the free Commons image is the offline-capable default.
 */
class WikiHelper : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY dataChanged)
    Q_PROPERTY(QString imageUrl READ imageUrl NOTIFY dataChanged)
    Q_PROPERTY(QString wikiUrl READ wikiUrl NOTIFY dataChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY dataChanged)
    Q_PROPERTY(bool showImages READ showImages WRITE setShowImages NOTIFY showImagesChanged)
    Q_PROPERTY(bool onlineLookups READ onlineLookups WRITE setOnlineLookups NOTIFY onlineLookupsChanged)

public:
    explicit WikiHelper(QObject *parent = nullptr);
    ~WikiHelper() override;

    QString summary() const { return m_summary; }
    QString imageUrl() const { return m_imageUrl; }
    QString wikiUrl() const { return m_wikiUrl; }
    bool loading() const { return m_loading; }
    bool showImages() const { return m_showImages; }
    void setShowImages(bool v);
    bool onlineLookups() const { return m_onlineLookups; }
    void setOnlineLookups(bool v);

    Q_INVOKABLE void fetch(const QString &sciName, const QString &commonEn);
    Q_INVOKABLE QString cachedImage(const QString &sciName) const;
    Q_INVOKABLE QString macaulayUrl(const QString &sciName) const;

public slots:
    // Journal hook: prefetch image as soon as a bird is confirmed so the
    // live card shows a picture without waiting for the detail page.
    void prefetch(const QString &sciName, const QString &commonLocal,
                  const QString &commonEn, double confidence,
                  const QString &timestamp, double lat, double lon);

signals:
    void dataChanged();
    void showImagesChanged();
    void onlineLookupsChanged();
    void imageReady(const QString &sciName, const QString &localPath);

private:
    void fetchSummary(const QString &title, const QString &lang, bool fallback,
                      int requestId);
    void fetchImage(const QString &sciName, const QString &commonEn);
    static QString safeImageName(const QString &sciName);
    static bool allowedHttpsHost(const QUrl &url);

    QNetworkAccessManager *m_net = nullptr;
    QString m_summary, m_imageUrl, m_wikiUrl;
    bool m_loading = false;
    bool m_showImages = true;
    bool m_onlineLookups = false; // opt-in default; no network without consent
    int m_requestId = 0;
    QMap<QString, QString> m_cache; // sciName -> local path
    QSet<QString> m_pendingImages;  // avoid duplicate Commons requests
    QMap<QString, qint64> m_lastPrefetchMs;
};

#endif

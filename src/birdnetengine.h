#ifndef BIRDNETENGINE_H
#define BIRDNETENGINE_H

#include <QObject>
#include <QVector>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QNetworkAccessManager>
#include <QDate>
#include <QTimer>
#include <QFutureWatcher>

struct ModelImportResult {
    bool ok = false;
    QString message;
};

class AudioCapture;
class JournalModel;
class BirdNetLiteRt;
class InferenceWorker;
class QThread;

/*
 * BirdNetEngine
 *
 * Owns the offline BirdNET pipeline:
 *  - downloads + caches the BirdNET+ V3.0 Global 12K model on FIRST launch
  *    (~68 MB FP16 pruned TFLite + Labels.csv, Zenodo)
  *    into ~/.local/share/harbour-fogelit/models/
 *  - loads multilingual labels (device locale -> English -> Latin fallback)
 *  - receives 3 s PCM chunks from AudioCapture and runs native LiteRT
 *    inference on aarch64; the embedded heuristic is only available behind
 *    the explicit [selftest] mockBackend=true hook
 *  - emits detectionConfirmed() for journal + live UI
 *
 * Fully offline after first launch except Wikipedia/image fetch (on demand).
 */
class BirdNetEngine : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool modelReady READ modelReady NOTIFY modelReadyChanged)
    Q_PROPERTY(double downloadProgress READ downloadProgress NOTIFY downloadProgressChanged)
    Q_PROPERTY(bool downloading READ downloading NOTIFY downloadStatusChanged)
    Q_PROPERTY(QString downloadStatus READ downloadStatus NOTIFY downloadStatusChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY listeningChanged)
    Q_PROPERTY(bool fileAnalysis READ fileAnalysis NOTIFY listeningChanged)
    Q_PROPERTY(bool useDate READ useDate WRITE setUseDate NOTIFY useDateChanged)
    Q_PROPERTY(bool useLocation READ useLocation WRITE setUseLocation NOTIFY useLocationChanged)
    Q_PROPERTY(bool onlyBirds READ onlyBirds WRITE setOnlyBirds NOTIFY onlyBirdsChanged)
    Q_PROPERTY(double latitude READ latitude NOTIFY positionChanged)
    Q_PROPERTY(double longitude READ longitude NOTIFY positionChanged)
    Q_PROPERTY(bool manualUse READ manualUse WRITE setManualUse NOTIFY manualUseChanged)
    Q_PROPERTY(double manualLat READ manualLat WRITE setManualLat NOTIFY manualUseChanged)
    Q_PROPERTY(double manualLon READ manualLon WRITE setManualLon NOTIFY manualUseChanged)
    Q_PROPERTY(float threshold READ threshold WRITE setThreshold NOTIFY thresholdChanged)
    Q_PROPERTY(float sensitivity READ sensitivity WRITE setSensitivity NOTIFY sensitivityChanged)
    Q_PROPERTY(bool metaExtended READ metaExtended WRITE setMetaExtended NOTIFY metaExtendedChanged)
    Q_PROPERTY(float metaInfluence READ metaInfluence WRITE setMetaInfluence NOTIFY metaInfluenceChanged)
    Q_PROPERTY(bool saveDetections READ saveDetections WRITE setSaveDetections NOTIFY saveDetectionsChanged)
    Q_PROPERTY(QString uiLocale READ uiLocale NOTIFY uiLocaleChanged)
    Q_PROPERTY(QString backend READ backend NOTIFY backendChanged)
    // Official BirdNET Geomodel V3.0.4: offline location/season prior.
    Q_PROPERTY(bool geoReady READ geoReady NOTIFY geoStatusChanged)
    Q_PROPERTY(bool geoActive READ geoActive NOTIFY geoStatusChanged)
    Q_PROPERTY(int geoMode READ geoMode WRITE setGeoMode NOTIFY geoModeChanged)
    Q_PROPERTY(bool geoFilterEnabled READ geoFilterEnabled WRITE setGeoFilterEnabled
               NOTIFY geoFilterEnabledChanged)
    Q_PROPERTY(bool fileAnalysisGeoOverride READ fileAnalysisGeoOverride
               NOTIFY listeningChanged)
    Q_PROPERTY(QString geoStatus READ geoStatus NOTIFY geoStatusChanged)
    Q_PROPERTY(int geoMappedSpecies READ geoMappedSpecies NOTIFY geoStatusChanged)
    Q_PROPERTY(QString captureError READ captureError NOTIFY captureErrorChanged)
    // Debounced current detection for the pinned card and the cover.
    Q_PROPERTY(bool hasCurrentDetection READ hasCurrentDetection NOTIFY currentDetectionChanged)
    Q_PROPERTY(QString currentSciName READ currentSciName NOTIFY currentDetectionChanged)
    Q_PROPERTY(QString currentCommonName READ currentCommonName NOTIFY currentDetectionChanged)
    Q_PROPERTY(QString currentCommonEn READ currentCommonEn NOTIFY currentDetectionChanged)
    Q_PROPERTY(double currentConfidence READ currentConfidence NOTIFY currentDetectionChanged)
    Q_PROPERTY(QString currentTimestamp READ currentTimestamp NOTIFY currentDetectionChanged)
    Q_PROPERTY(int currentElapsedMs READ currentElapsedMs NOTIFY currentElapsedChanged)
    // Browser/manual model import from Documents/harbour-fogelit/models/.
    Q_PROPERTY(QString stagingDir READ stagingDir CONSTANT)
    Q_PROPERTY(bool stagedModelsAvailable READ stagedModelsAvailable NOTIFY importStatusChanged)
    Q_PROPERTY(bool importing READ importing NOTIFY importStatusChanged)
    Q_PROPERTY(QString importStatus READ importStatus NOTIFY importStatusChanged)

public:
    explicit BirdNetEngine(QObject *parent = nullptr);
    ~BirdNetEngine() override;

    bool modelReady() const { return m_modelReady; }
    double downloadProgress() const { return m_downloadProgress; }
    bool downloading() const { return m_downloading; }
    QString downloadStatus() const { return m_downloadStatus; }
    bool listening() const { return m_listening; }
    bool fileAnalysis() const { return m_fileAnalysis; }
    bool inputActive() const { return m_listening || m_fileAnalysis; }
    bool useDate() const { return m_useDate; }
    bool useLocation() const { return m_useLocation; }
    bool onlyBirds() const { return m_onlyBirds; }
    double latitude() const { return m_lat; }
    double longitude() const { return m_lon; }
    bool manualUse() const { return m_manualUse; }
    double manualLat() const { return m_manualLat; }
    double manualLon() const { return m_manualLon; }
    // Effective position: manual entry wins over GPS (whoBIRD parity for
    // analysing recordings from other locations).
    double effLat() const { return m_manualUse ? m_manualLat : m_lat; }
    double effLon() const { return m_manualUse ? m_manualLon : m_lon; }
    float threshold() const { return m_threshold; }
    float sensitivity() const { return m_sensitivity; }
    bool metaExtended() const { return m_metaExtended; }
    float metaInfluence() const { return m_metaInfluence; }
    bool saveDetections() const { return m_saveDetections; }
    QString uiLocale() const { return m_uiLocale; }
    QString backend() const { return m_backend; }
    bool geoReady() const { return m_geoReady; }
    bool geoActive() const;
    int geoMode() const { return m_geoMode; }
    bool geoFilterEnabled() const { return m_geoMode != 0; }
    bool fileAnalysisGeoOverride() const { return m_fileAnalysis && m_fileAnalysisGeoOverride; }
    QString geoStatus() const { return m_geoStatus; }
    int geoMappedSpecies() const { return m_geoIndexBySci.size(); }
    QString captureError() const { return m_captureError; }
    bool hasCurrentDetection() const { return !m_currentSci.isEmpty(); }
    QString currentSciName() const { return m_currentSci; }
    QString currentCommonName() const { return m_currentLocal; }
    QString currentCommonEn() const { return m_currentEn; }
    double currentConfidence() const { return m_currentConfidence; }
    QString currentTimestamp() const { return m_currentTimestamp; }
    int currentElapsedMs() const { return m_currentElapsedMs; }
    QString stagingDir() const;
    bool stagedModelsAvailable() const { return m_stagedModelsAvailable; }
    bool importing() const { return m_importWatcher != nullptr; }
    QString importStatus() const { return m_importStatus; }

    void setAudioCapture(AudioCapture *a) { m_audio = a; }

    Q_INVOKABLE QString modelDir() const;
    Q_INVOKABLE void checkModel();          // called on launch
    Q_INVOKABLE void downloadModel();       // first-launch download
    Q_INVOKABLE bool canImportStagedModels() const;
    Q_INVOKABLE void importStagedModels();
    Q_INVOKABLE void expireCurrentDetection();
    Q_INVOKABLE QString taxonGroup(const QString &sciName) const;
    Q_INVOKABLE QString fileUrl(const QString &path) const;
    Q_INVOKABLE void start();               // immediate recognition on launch
    // Uploaded recordings are from an unknown place/time, so by default the
    // geo/date prior is bypassed while analysing them.
    Q_INVOKABLE void prepareFileAnalysis(bool overrideGeo = true);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setPosition(double lat, double lon);
    Q_INVOKABLE void setManualUse(bool v);
    Q_INVOKABLE void setManualLat(double v);
    Q_INVOKABLE void setManualLon(double v);
    Q_INVOKABLE void setUseDate(bool v);
    Q_INVOKABLE void setUseLocation(bool v);
    Q_INVOKABLE void setOnlyBirds(bool v);
    Q_INVOKABLE bool isBird(const QString &sciName) const;
    QStringList birdSpecies() const; // scientific names with taxon Aves
    Q_INVOKABLE void setThreshold(float v);
    Q_INVOKABLE void setSensitivity(float v);
    Q_INVOKABLE void setMetaExtended(bool v);
    Q_INVOKABLE void setMetaInfluence(float v);
    Q_INVOKABLE void setGeoMode(int mode);
    Q_INVOKABLE void setGeoFilterEnabled(bool enabled);
    Q_INVOKABLE void setSaveDetections(bool v);
    Q_INVOKABLE QString confidenceColor(double c) const;
    Q_INVOKABLE QString confidenceLabel(double c) const;
    // "Cyanocitta cristata_Blue Jay" -> parts
    Q_INVOKABLE QString scientificOf(const QString &label) const;
    Q_INVOKABLE QString englishOf(const QString &label) const;
    Q_INVOKABLE QString localOf(const QString &label) const;
    Q_INVOKABLE QString macaulayUrl(const QString &sciName) const;

public slots:
    void processChunk(const QVector<float> &samples);
    void onCaptureFailed(const QString &message);

signals:
    void modelReadyChanged();
    void downloadProgressChanged();
    void downloadStatusChanged();
    void listeningChanged();
    void useDateChanged();
    void useLocationChanged();
    void onlyBirdsChanged();
    void manualUseChanged();
    void positionChanged();
    void thresholdChanged();
    void sensitivityChanged();
    void metaExtendedChanged();
    void metaInfluenceChanged();
    void saveDetectionsChanged();
    void uiLocaleChanged();
    void backendChanged();
    void taxonomyChanged(); // label map refreshed; journal filter must follow
    void geoStatusChanged();
    void geoModeChanged();
    void geoFilterEnabledChanged();
    void captureErrorChanged();
    void downloadFinished(bool ok);
    void importStatusChanged();
    void importFinished(bool ok, const QString &message);
    void modelsImported();

    // Debounced current detection. The no-arg signal backs the QML properties;
    // the arg-bearing signal lets the live page move the old card reliably.
    void currentDetectionChanged();
    void currentElapsedChanged();
    void currentDetectionUpdated(const QString &sciName, const QString &commonLocal,
                                 const QString &commonEn, double confidence,
                                 const QString &timestamp);

    // Live UI: newest detections first; QML prepends.
    // args: sciName, commonLocal, commonEn, confidence 0..1, ISO timestamp
    void liveDetection(const QString &sciName, const QString &commonLocal,
                       const QString &commonEn, double confidence,
                       const QString &timestamp);
    // Journal: same + lat/lon snapshot
    void detectionConfirmed(const QString &sciName, const QString &commonLocal,
                            const QString &commonEn, double confidence,
                            const QString &timestamp, double lat, double lon);
    // File analysis is paced by inference completion: AudioCapture emits the
    // next chunk only after this signal, so a long WAV cannot flood the queue.
    void chunkProcessed();

private slots:
    void onSwitchChallengeTimeout();
    void onCurrentExpiryTimeout();
    void onImportFinished();

#ifdef HAS_LITERT
    void onWorkerInitialized(bool ok, const QString &error, int inputSamples,
                             int outputClasses, const QString &runtimeVersion,
                             quint64 generation);
    void onWorkerScores(const QVector<float> &scores, quint64 requestId,
                        quint64 generation, const QString &error);
    void onWorkerTiming(const QString &phase, qint64 elapsedMs);
    void onGeoInitialized(bool ok, const QString &error, int outputClasses,
                          quint64 generation);
    void onGeoScoresReady(const QVector<float> &scores, quint64 requestId,
                          quint64 generation, const QString &error);
#endif

private:
    void ensureBackend();
    void loadLabels();
    void startModelDownload(int fileIndex, int urlIndex);
    QString labelsCsvPath() const;
    QString audioModelPath() const;
    void runInference(const QVector<float> &samples);
    void emitScored(QMap<QString, double> scored);
    QMap<QString, double> mockInference(const QVector<float> &samples);
    double applyGeoPrior(const QString &sciName, double conf) const;
    void updateLocale();
    void setBackend(const QString &b);
    void setCaptureError(const QString &message);
    void noteCurrentDetection(const QString &sci, const QString &local,
                              const QString &en, double conf,
                              const QString &timestamp);
    void setCurrentDetection(const QString &sci, const QString &local,
                             const QString &en, double conf,
                             const QString &timestamp);
    void clearCurrentDetection();
    void updateStagedModelsAvailable();
    // --- Native LiteRT (HAS_LITERT, aarch64 only) ---
    void requestBackendInit();
    void dispatchChunk(const QVector<float> &samples);
    void sendChunkToWorker(const QVector<float> &samples);
    static qint64 currentRssKb();
    // --- Offline BirdNET Geomodel V3.0.4 ---
    QString geoModelPath() const;
    QString geoLabelsPath() const;
    bool loadGeoLabels();
    void setGeoStatus(const QString &status);
    void scheduleGeoUpdate();
    void requestGeoInit();
    void requestGeomodelUpdate();
    int currentGeoWeek() const;
    bool hasEffectivePosition() const;
    static QString normalizedSciName(const QString &sciName);
    // whoBIRD "save wav": persist the triggering chunk per detection.
    void saveDetectionAudio(const QString &sciName);

private:
    AudioCapture *m_audio = nullptr;

    bool m_modelReady = false;
    double m_downloadProgress = 0;
    bool m_downloading = false;
    QString m_downloadStatus;
    bool m_listening = false;
    bool m_fileAnalysis = false;
    bool m_fileAnalysisGeoOverride = false; // transient, never persisted

    bool m_useDate = true;
    bool m_useLocation = true;
    bool m_onlyBirds = true; // hide non-bird V3 classes from view and journal
    double m_lat = 60.1699;  // Helsinki default until GPS fix
    double m_lon = 24.9384;
    bool m_hasFix = false;
    bool m_manualUse = false; // analyse recordings from other places
    double m_manualLat = 60.1699;
    double m_manualLon = 24.9384;

    float m_threshold = 0.30f;   // minimum confidence to show
    float m_sensitivity = 1.0f;  // 0.5..1.5 maps to sigmoid shaping
    bool m_metaExtended = true;  // retained for config compatibility
    float m_metaInfluence = 1.0f; // 0..1 strength of the geo prior re-ranking
    bool m_saveDetections = false; // whoBIRD "save wav": keep audio per detection
    QVector<float> m_lastChunk;   // latest 3 s chunk (for wav saving)

    QString m_uiLocale = QStringLiteral("en");
    bool m_labelsLoaded = false;
    QString m_loadedLabelsLocale;
    // label: "Sci Name_Common (locale)" — Labels.csv row order IS the
    // classifier output order, so keep it for index -> species mapping.
    QStringList m_labelsLocal;
    QStringList m_labelsEn;
    QStringList m_orderedSci; // scientific names in model-output order
    QMap<QString, QString> m_sciToLocal;
    QMap<QString, QString> m_sciToEn;
    QMap<QString, QString> m_sciToTaxon;

    QNetworkAccessManager *m_net = nullptr;

    // anti-spam: last emit per species
    QMap<QString, qint64> m_lastEmit;
    // Active inference backend: "litert" | "mock" | "unavailable"
    QString m_backend = QStringLiteral("unavailable");
    QString m_captureError;
    bool m_mockTest = false; // only [selftest] mockBackend=true

    // Geomodel: 0=Off, 1=Balanced (default), 2=Strict.
    bool m_geoReady = false;
    bool m_geoLabelsLoaded = false;
    bool m_geoInitPending = false;
    int m_geoMode = 1;
    int m_geoFilterMode = 1; // remembered mode while the filter switch is off
    QString m_geoStatus;
    QMap<QString, int> m_geoIndexBySci;
    QVector<float> m_geoScores;
    QTimer m_geoTimer;
    QTimer m_weekTimer;
    int m_lastGeoWeek = -1;
    quint64 m_geoGeneration = 0;
    quint64 m_geoRequestCounter = 0;
    quint64 m_geoPendingRequest = 0;

    // Two-tier live view: the cover and pinned card follow this debounced
    // detection, not the raw newest result.
    QString m_currentSci, m_currentLocal, m_currentEn, m_currentTimestamp;
    double m_currentConfidence = 0.0;
    qint64 m_currentLastSeenMs = 0;
    int m_currentElapsedMs = 0;
    QString m_challengerSci, m_challengerLocal, m_challengerEn, m_challengerTimestamp;
    double m_challengerConfidence = 0.0;
    QTimer m_switchTimer;
    QTimer m_expiryTimer;

    // Browser/manual model import is hashed off the GUI thread.
    bool m_stagedModelsAvailable = false;
    QString m_importStatus;
    QFutureWatcher<ModelImportResult> *m_importWatcher = nullptr;

#ifdef HAS_LITERT
    QThread *m_inferThread = nullptr;
    InferenceWorker *m_inferWorker = nullptr;
    bool m_backendInitializing = false;
    bool m_inFlight = false;
    bool m_pendingValid = false;
    QVector<float> m_pendingChunk;
    quint64 m_generation = 0;
    quint64 m_requestCounter = 0;
    quint64 m_inFlightRequest = 0;
    quint64 m_processedChunks = 0;
    quint64 m_droppedChunks = 0;
    qint64 m_lastPredictMs = 0;
    qint64 m_lastPerfLogMs = 0;
#endif
};

#endif

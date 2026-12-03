#ifndef INFERENCEWORKER_H
#define INFERENCEWORKER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <QtGlobal>

class BirdNetLiteRt;

/*
 * InferenceWorker
 *
 * Owns the native BirdNET LiteRT runtime and lives on a dedicated QThread.
 * BirdNetEngine stays on the GUI thread and sends one 3 s chunk at a time.
 * Model init and predict() must never run on the GUI thread: a single V3
 * inference can take seconds on a phone and would otherwise starve QML.
 */
class InferenceWorker : public QObject
{
    Q_OBJECT

public:
    explicit InferenceWorker(QObject *parent = nullptr);
    ~InferenceWorker() override;

    InferenceWorker(const InferenceWorker &) = delete;
    InferenceWorker &operator=(const InferenceWorker &) = delete;

public slots:
    // Used only during shutdown: called on the worker thread so it can move
    // itself back to the GUI thread before that thread's event loop stops.
    void handBackTo(QObject *targetThread);
    void initialize(const QString &modelPath, int inputSamples, quint64 generation);
    void predict(const QVector<float> &samples, quint64 requestId,
                 quint64 generation);

    // Separate, tiny Geomodel instance. It takes [lat, lon, week] and is
    // recomputed only when the effective location or week changes.
    void initializeGeomodel(const QString &modelPath, quint64 generation);
    void predictGeomodel(double lat, double lon, double week,
                         quint64 requestId, quint64 generation);

signals:
    void initialized(bool ok, const QString &error, int inputSamples,
                     int outputClasses, const QString &runtimeVersion,
                     quint64 generation);
    void scoresReady(const QVector<float> &scores, quint64 requestId,
                     quint64 generation, const QString &error);
    void geoInitialized(bool ok, const QString &error, int outputClasses,
                        quint64 generation);
    void geoScoresReady(const QVector<float> &scores, quint64 requestId,
                        quint64 generation, const QString &error);
    void timing(const QString &phase, qint64 elapsedMs);

private:
#ifdef HAS_LITERT
    BirdNetLiteRt *m_litert = nullptr;
    BirdNetLiteRt *m_geo = nullptr;
    QString m_modelPath;
    QString m_geoPath;
    int m_inputSamples = 0;
#endif
};

#endif // INFERENCEWORKER_H

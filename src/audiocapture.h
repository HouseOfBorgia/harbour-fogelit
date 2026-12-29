#ifndef AUDIOCAPTURE_H
#define AUDIOCAPTURE_H

#include <QObject>
#include <QAudioInput>
#include <QAudioFormat>
#include <QIODevice>
#include <QVector>
#include <QTimer>
#include <QFutureWatcher>

struct WavDecodeResult {
    bool ok = false;
    QString error;
    QVector<float> samples;
    double z1 = 0.0;
    double z2 = 0.0;
};

/*
 * AudioCapture
 *
 * Records mono 32 kHz 16-bit PCM from the default microphone,
 * applies an optional 2nd-order Butterworth high-pass filter
 * (disabled by default for BirdNET+ V3.0, which expects raw audio),
 * and emits fixed 3-second chunks (96000 samples).
 *
 * Sailfish OS note: Qt 5.6 -> QAudioInput push-mode with a
 * custom QIODevice sink. No Qt6 CaptureSession API here.
 */
class AudioCapture : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(bool hpfEnabled READ hpfEnabled WRITE setHpfEnabled NOTIFY hpfEnabledChanged)
    Q_PROPERTY(int hpfCutoffHz READ hpfCutoffHz WRITE setHpfCutoffHz NOTIFY hpfCutoffHzChanged)
    Q_PROPERTY(float level READ level NOTIFY levelChanged)
    Q_PROPERTY(int sampleRate READ sampleRate CONSTANT)
    Q_PROPERTY(bool micInUse READ micInUse NOTIFY captureErrorChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY captureErrorChanged)
    Q_PROPERTY(bool fileAnalysisBusy READ fileAnalysisBusy NOTIFY fileAnalysisBusyChanged)
    // 0..1 share of the current recording already sent for analysis.
    Q_PROPERTY(double fileProgress READ fileProgress NOTIFY fileProgressChanged)

public:
    explicit AudioCapture(QObject *parent = nullptr);
    ~AudioCapture();

    bool isRunning() const { return m_running; }
    bool hpfEnabled() const { return m_hpfEnabled; }
    int hpfCutoffHz() const { return m_hpfCutoffHz; }
    float level() const { return m_level; }
    int sampleRate() const { return 32000; }
    bool micInUse() const { return m_micInUse; }
    QString lastError() const { return m_lastError; }
    bool fileAnalysisBusy() const { return m_decodeWatcher != nullptr; }
    double fileProgress() const
    {
        return m_fileAudio.isEmpty() ? 0.0
                                     : qMin(1.0, double(m_fileOffset) / m_fileAudio.size());
    }

    // For file-analysis mode: decode a WAV file (any rate/channels,
    // PCM 8/16/24/32-bit or float32), resample to mono 32 kHz float
    // (-1..1) and emit 3 s chunks like the microphone path.
    // Returns "" on success or a translatable error message.
    Q_INVOKABLE QString feedFileBuffer(const QString &wavPath);

public slots:
    void start();
    void stop();
    void setHpfEnabled(bool v);
    void setHpfCutoffHz(int hz);
    // Paced file analysis: called by BirdNetEngine after each chunk result.
    void onChunkConsumed();

signals:
    void runningChanged();
    void hpfEnabledChanged();
    void hpfCutoffHzChanged();
    void levelChanged();
    void captureErrorChanged();
    void captureFailed(const QString &message);
    void fileAnalysisBusyChanged();
    void fileAnalysisFinished(bool ok, const QString &message);
    void fileAnalysisComplete();
    void fileProgressChanged();
    // 3 s mono float chunk @32kHz (96000 samples). Hop is configurable
    // (default 3 s / no overlap; 48000 gives the old 1.5 s overlap).
    void chunkReady(const QVector<float> &samples);

private slots:
    void onData();
    void onInputStateChanged(QAudio::State state);
    void onWavDecodeFinished();

private:
    void setupFilter();
    void handleCaptureError(QAudio::Error error);
    void clearCaptureError();

    float filterSample(float x);
    void emitNextFileChunk();

    QAudioInput *m_input = nullptr;
    QIODevice *m_device = nullptr;
    QAudioFormat m_format;

    bool m_running = false;
    bool m_hpfEnabled = true;
    int m_hpfCutoffHz = 750; // good default for bird song; user-adjustable 200..2000

    // Biquad high-pass state (transposed direct form II)
    double m_b0 = 0, m_b1 = 0, m_b2 = 0, m_a1 = 0, m_a2 = 0;
    double m_z1 = 0, m_z2 = 0;

    QVector<float> m_ring;   // fixed circular buffer, never shifted
    int m_ringPos = 0;
    int m_ringCount = 0;
    int m_emitHop = 96000;  // 3 s by default; 48000 = old 1.5 s overlap
    int m_chunkLen = 96000; // 3 s
    int m_sinceEmit = 0;
    qint64 m_lastLevelEmitMs = 0;

    // Paced file analysis: decoded samples are kept once, then one chunk is
    // emitted per BirdNetEngine::chunkProcessed() signal. This prevents a long
    // recording from posting hundreds of queued chunks at once.
    QVector<float> m_fileAudio;
    int m_fileOffset = 0;
    bool m_fileActive = false;

    float m_level = 0.0f;
    bool m_micInUse = false;
    QString m_lastError;
    QFutureWatcher<WavDecodeResult> *m_decodeWatcher = nullptr;
    QString m_currentFilePath;

    // Demo fallback: if no microphone (emulator / desktop qmlscene),
    // synthesize silence + timer so UI stays testable.
    QTimer *m_demoTimer = nullptr;
    bool m_demoMode = false;
};

#endif

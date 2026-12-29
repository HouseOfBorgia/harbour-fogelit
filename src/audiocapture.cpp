#include "audiocapture.h"
#include <QAudioDeviceInfo>
#include <QAudioInput>
#include <QtMath>
#include <QFile>
#include <QFileInfo>
#include <QDebug>
#include <QDateTime>
#include <QSettings>
#include <QtConcurrent/QtConcurrentRun>
#include <cstring>

// WAV decoding is deliberately a free function so QtConcurrent can run it off
// the GUI thread. A whole recording can be hundreds of megabytes; parsing and
// resampling it in a QML callback was a device-wide stall risk.
static WavDecodeResult decodeWavFile(const QString &wavPath,
                                     bool hpfEnabled,
                                     double b0, double b1, double b2,
                                     double a1, double a2,
                                     double z1, double z2)
{
    WavDecodeResult result;
    const QFileInfo info(wavPath);
    if (!info.exists()) {
        result.error = QObject::tr("Cannot open file");
        return result;
    }
    if (info.size() > qint64(128) * 1024 * 1024) {
        result.error = QObject::tr("File is too large (128 MB limit)");
        return result;
    }

    QFile f(wavPath);
    if (!f.open(QIODevice::ReadOnly)) {
        result.error = QObject::tr("Cannot open file");
        return result;
    }
    const QByteArray all = f.readAll();
    if (all.size() < 44
            || memcmp(all.constData(), "RIFF", 4) != 0
            || memcmp(all.constData() + 8, "WAVE", 4) != 0) {
        result.error = QObject::tr("Not a WAV file (mp3/m4a are not supported)");
        return result;
    }
    const char *d = all.constData();
    const int size = all.size();
    auto u16le = [&](int o) -> quint16 {
        return quint16(quint8(d[o])) | (quint16(quint8(d[o + 1])) << 8);
    };
    auto u32le = [&](int o) -> quint32 {
        return quint32(quint8(d[o])) | (quint32(quint8(d[o + 1])) << 8)
             | (quint32(quint8(d[o + 2])) << 16) | (quint32(quint8(d[o + 3])) << 24);
    };
    int fmtAudio = -1, fmtCh = 0, fmtRate = 0, fmtBits = 0;
    int dataOff = -1, dataLen = 0;
    int pos = 12;
    while (pos + 8 <= size) {
        const bool isFmt = memcmp(d + pos, "fmt ", 4) == 0;
        const bool isData = memcmp(d + pos, "data", 4) == 0;
        const quint32 sz = u32le(pos + 4);
        if (sz > quint32(size - pos - 8)) break;
        if (isFmt && sz >= 16 && fmtAudio < 0) {
            fmtAudio = u16le(pos + 8);
            fmtCh = u16le(pos + 10);
            fmtRate = int(u32le(pos + 12));
            fmtBits = u16le(pos + 22);
        } else if (isData && dataOff < 0) {
            dataOff = pos + 8;
            dataLen = int(sz);
        }
        pos += 8 + int(sz) + (int(sz) & 1);
    }
    if (fmtAudio < 0 || dataOff < 0) {
        result.error = QObject::tr("Unsupported WAV layout");
        return result;
    }
    if (fmtCh <= 0 || fmtCh > 32 || fmtRate < 4000 || fmtRate > 192000) {
        result.error = QObject::tr("Unsupported WAV format");
        return result;
    }
    if (fmtBits != 8 && fmtBits != 16 && fmtBits != 24 && fmtBits != 32) {
        result.error = QObject::tr("Only 8/16/24/32-bit WAV is supported");
        return result;
    }
    if (fmtAudio != 1 && fmtAudio != 3) {
        result.error = QObject::tr("Only PCM WAV is supported (no mp3/m4a)");
        return result;
    }
    if (fmtAudio == 3 && fmtBits != 32) {
        result.error = QObject::tr("Only 32-bit float WAV is supported");
        return result;
    }
    const int bytesPerSample = fmtBits / 8;
    const qint64 frames = qint64(dataLen) / (bytesPerSample * qMax(1, fmtCh));
    if (frames <= 0) {
        result.error = QObject::tr("No audio in file");
        return result;
    }
    // Ten minutes is ample for one BirdNET session and bounds both memory and
    // processing time for malformed files.
    if (frames > qint64(600) * fmtRate) {
        result.error = QObject::tr("File is longer than 10 minutes");
        return result;
    }

    const char *pcm = d + dataOff;
    QVector<float> mono;
    mono.reserve(int(frames));
    for (qint64 i = 0; i < frames; ++i) {
        double s = 0;
        for (int c = 0; c < fmtCh; ++c) {
            const char *p = pcm + (i * fmtCh + c) * bytesPerSample;
            double v = 0;
            if (fmtAudio == 3) {
                float fv = 0;
                memcpy(&fv, p, 4);
                v = fv;
            } else if (fmtBits == 8) {
                v = (double(quint8(p[0])) - 128.0) / 128.0;
            } else if (fmtBits == 16) {
                qint16 sv = qint16(u16le(int(p - d)));
                v = double(sv) / 32768.0;
            } else if (fmtBits == 24) {
                qint32 sv = (qint32(quint8(p[0]))) | (qint32(quint8(p[1])) << 8)
                          | (qint32(qint8(p[2])) << 16);
                v = double(sv) / 8388608.0;
            } else {
                qint32 sv = qint32(u32le(int(p - d)));
                v = double(sv) / 2147483648.0;
            }
            s += v;
        }
        s /= qMax(1, fmtCh);
        mono.append(float(qBound(-1.0, s, 1.0)));
    }

    QVector<float> out;
    if (fmtRate == 32000) {
        out = mono;
    } else {
        const double ratio = double(fmtRate) / 32000.0;
        const int n = int(mono.size() / ratio);
        if (n <= 0) {
            result.error = QObject::tr("No audio in file");
            return result;
        }
        out.reserve(n);
        for (int i = 0; i < n; ++i) {
            const double src = i * ratio;
            const int i0 = int(src);
            const double frac = src - i0;
            const float a = mono[qMin(i0, mono.size() - 1)];
            const float b = mono[qMin(i0 + 1, mono.size() - 1)];
            out.append(float(a + (b - a) * frac));
        }
    }

    if (hpfEnabled) {
        for (int i = 0; i < out.size(); ++i) {
            const double x = out.at(i);
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            out[i] = float(y);
        }
    }
    result.z1 = z1;
    result.z2 = z2;
    result.samples = out;
    result.ok = true;
    return result;
}

AudioCapture::AudioCapture(QObject *parent) : QObject(parent)
{
    QSettings s;
    m_hpfEnabled = s.value(QStringLiteral("hpfEnabled"), false).toBool();
    m_hpfCutoffHz = s.value(QStringLiteral("hpfCutoffHz"), 750).toInt();
    // 3 s chunks with no overlap by default halves CPU load versus 1.5 s
    // sliding windows. Users who want maximum temporal overlap can set
    // [general] emitHopSamples=48000 via QSettings.
    m_emitHop = s.value(QStringLiteral("emitHopSamples"), 96000).toInt();
    m_emitHop = qBound(m_chunkLen / 2, m_emitHop, m_chunkLen);
    m_format.setSampleRate(32000);
    m_format.setChannelCount(1);
    m_format.setSampleSize(16);
    m_format.setCodec(QStringLiteral("audio/pcm"));
    m_format.setByteOrder(QAudioFormat::LittleEndian);
    m_format.setSampleType(QAudioFormat::SignedInt);

    QAudioDeviceInfo info = QAudioDeviceInfo::defaultInputDevice();
    if (!info.isFormatSupported(m_format)) {
        qWarning() << "32k mono not supported, using nearest";
        m_format = info.nearestFormat(m_format);
    }
    setupFilter();
    // Fixed circular buffer: writing a sample is O(1) and never memmoves the
    // whole history. The old front-remove approach copied hundreds of kB per
    // audio callback and starved the GUI thread.
    m_ring.resize(m_chunkLen + m_emitHop);
}

AudioCapture::~AudioCapture()
{
    stop();
    if (m_decodeWatcher) {
        m_decodeWatcher->cancel();
        m_decodeWatcher->waitForFinished();
        m_decodeWatcher->deleteLater();
        m_decodeWatcher = nullptr;
    }
}

void AudioCapture::setupFilter()
{
    // 2nd-order Butterworth high-pass, RBJ cookbook.
    double fs = 32000.0;
    double f0 = qBound(80.0, (double)m_hpfCutoffHz, 4000.0);
    double w0 = 2.0 * M_PI * f0 / fs;
    double alpha = qSin(w0) / 1.41421356; // Q = 1/sqrt(2)
    double cosw = qCos(w0);
    double b0 =  (1.0 + cosw) / 2.0;
    double b1 = -(1.0 + cosw);
    double b2 =  (1.0 + cosw) / 2.0;
    double a0 =  1.0 + alpha;
    double a1 = -2.0 * cosw;
    double a2 =  1.0 - alpha;
    m_b0 = b0 / a0; m_b1 = b1 / a0; m_b2 = b2 / a0;
    m_a1 = a1 / a0; m_a2 = a2 / a0;
    m_z1 = m_z2 = 0.0;
}

float AudioCapture::filterSample(float x)
{
    if (!m_hpfEnabled) return x;
    double y = m_b0 * x + m_z1;
    m_z1 = m_b1 * x - m_a1 * y + m_z2;
    m_z2 = m_b2 * x - m_a2 * y;
    return (float)y;
}

void AudioCapture::clearCaptureError()
{
    if (!m_micInUse && m_lastError.isEmpty()) return;
    m_micInUse = false;
    m_lastError.clear();
    emit captureErrorChanged();
}

void AudioCapture::handleCaptureError(QAudio::Error error)
{
    bool busy = false;
    QString message;
    switch (error) {
    case QAudio::OpenError:
        busy = true;
        message = tr("Microphone is in use or unavailable");
        break;
    case QAudio::IOError:
        busy = true;
        message = tr("Microphone input failed");
        break;
    case QAudio::FatalError:
        busy = true;
        message = tr("Audio device error");
        break;
    case QAudio::UnderrunError:
        message = tr("Audio input underrun");
        break;
    case QAudio::NoError:
        return;
    }
    qWarning() << "[audio] capture error" << error << message;
    m_micInUse = busy;
    m_lastError = message;
    emit captureErrorChanged();
    emit captureFailed(message);
}

void AudioCapture::onInputStateChanged(QAudio::State state)
{
    if (state == QAudio::StoppedState && m_input
            && m_input->error() != QAudio::NoError) {
        handleCaptureError(m_input->error());
    }
}

void AudioCapture::start()
{
    if (m_running) return;
    clearCaptureError();
    m_ring.fill(0.0f);
    m_ringPos = 0;
    m_ringCount = 0;
    m_sinceEmit = 0;

    QAudioDeviceInfo info = QAudioDeviceInfo::defaultInputDevice();
    if (info.isNull()) {
        // Emulator / desktop fallback: demo timer emitting silence-level chunks
        qWarning() << "No audio input -> demo mode";
        m_demoMode = true;
        if (!m_demoTimer) {
            m_demoTimer = new QTimer(this);
            m_demoTimer->setInterval(3000);
            connect(m_demoTimer, &QTimer::timeout, this, [this]() {
                QVector<float> chunk(m_chunkLen, 0.0f);
                emit chunkReady(chunk);
            });
        }
        m_demoTimer->start();
        m_running = true;
        emit runningChanged();
        return;
    }
    m_demoMode = false;
    if (m_input) { delete m_input; m_input = nullptr; }
    m_input = new QAudioInput(info, m_format, this);
    // Pull mode: QAudioInput::start() returns a QIODevice we read from
    // whenever readyRead() fires (Qt 5.6 API).
    m_device = m_input->start();
    if (!m_device) {
        const QAudio::Error err = m_input->error();
        qWarning() << "QAudioInput failed:" << err;
        delete m_input; m_input = nullptr;
        handleCaptureError(err == QAudio::NoError ? QAudio::OpenError : err);
        return;
    }
    const QAudioFormat negotiated = m_input->format();
    if (negotiated.sampleRate() != 32000
            || negotiated.sampleSize() != 16
            || negotiated.channelCount() != 1) {
        qWarning() << "[audio] unsupported negotiated format" << negotiated;
        m_input->stop();
        delete m_input; m_input = nullptr; m_device = nullptr;
        m_micInUse = true;
        m_lastError = tr("Microphone does not support 32 kHz mono");
        emit captureErrorChanged();
        emit captureFailed(m_lastError);
        return;
    }
    connect(m_input, &QAudioInput::stateChanged,
            this, &AudioCapture::onInputStateChanged);
    connect(m_device, SIGNAL(readyRead()), this, SLOT(onData()));
    m_running = true;
    emit runningChanged();
}

void AudioCapture::stop()
{
    // Also cancels a paced file-analysis run, which does not set m_running.
    m_fileActive = false;
    m_fileAudio.clear();
    m_fileOffset = 0;
    emit fileProgressChanged();
    if (!m_running) return;
    if (m_demoTimer) m_demoTimer->stop();
    if (m_input) { m_input->stop(); delete m_input; m_input = nullptr; m_device = nullptr; }
    m_running = false;
    emit runningChanged();
}

void AudioCapture::onData()
{
    if (!m_device) return;
    QByteArray bytes = m_device->readAll();
    const qint16 *p = reinterpret_cast<const qint16*>(bytes.constData());
    int n = bytes.size() / 2;
    if (n <= 0) return;

    double peak = 0;
    const int size = m_ring.size();
    for (int i = 0; i < n; ++i) {
        float f = float(p[i]) / 32768.0f;
        f = filterSample(f);
        peak = qMax<double>(peak, qAbs((double)f));
        m_ring[m_ringPos] = f;
        m_ringPos = (m_ringPos + 1 == size) ? 0 : m_ringPos + 1;
        if (m_ringCount < size) ++m_ringCount;
    }
    m_level = m_level * 0.7f + float(peak) * 0.3f;

    // QML only needs a coarse meter. Emitting this at the audio callback rate
    // (often 100+ Hz) caused needless GUI-thread bindings during pulley drags.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastLevelEmitMs >= 100) {
        m_lastLevelEmitMs = now;
        emit levelChanged();
    }

    m_sinceEmit += n;
    if (m_sinceEmit >= m_emitHop && m_ringCount >= m_chunkLen) {
        m_sinceEmit = 0;
        QVector<float> chunk(m_chunkLen);
        int src = (m_ringPos - m_chunkLen + size) % size;
        for (int i = 0; i < m_chunkLen; ++i) {
            chunk[i] = m_ring[src];
            src = (src + 1 == size) ? 0 : src + 1;
        }
        emit chunkReady(chunk);
    }
}

void AudioCapture::emitNextFileChunk()
{
    if (!m_fileActive) return;
    if (m_fileOffset + m_chunkLen > m_fileAudio.size()) {
        m_fileActive = false;
        m_fileAudio.clear();
        m_fileOffset = 0;
        emit fileProgressChanged();
        emit fileAnalysisComplete();
        return;
    }
    emit chunkReady(m_fileAudio.mid(m_fileOffset, m_chunkLen));
    m_fileOffset += m_emitHop;
    emit fileProgressChanged();
}

void AudioCapture::onChunkConsumed()
{
    if (m_fileActive) emitNextFileChunk();
}

void AudioCapture::setHpfEnabled(bool v)
{
    if (m_hpfEnabled == v) return;
    m_hpfEnabled = v;
    QSettings().setValue(QStringLiteral("hpfEnabled"), v);
    m_z1 = m_z2 = 0;
    emit hpfEnabledChanged();
}

void AudioCapture::setHpfCutoffHz(int hz)
{
    hz = qBound(200, hz, 2000);
    if (m_hpfCutoffHz == hz) return;
    m_hpfCutoffHz = hz;
    QSettings().setValue(QStringLiteral("hpfCutoffHz"), hz);
    setupFilter();
    emit hpfCutoffHzChanged();
}

QString AudioCapture::feedFileBuffer(const QString &wavPath)
{
    // Never mix live microphone chunks with a paced file run.
    if (m_running) return tr("Stop listening before analysing a file");
    if (m_decodeWatcher) return tr("A file is already being decoded");
    if (wavPath.isEmpty()) return tr("Cannot open file");
    m_currentFilePath = QFileInfo(wavPath).fileName();

    auto *watcher = new QFutureWatcher<WavDecodeResult>(this);
    m_decodeWatcher = watcher;
    connect(watcher, &QFutureWatcher<WavDecodeResult>::finished,
            this, &AudioCapture::onWavDecodeFinished);
    emit fileAnalysisBusyChanged();
    // Qt 5's QtConcurrent::run() overloads stop at five arguments, so capture
    // the decoder parameters in a lambda. The lambda still runs on a pool
    // thread; only the watcher callback returns to the GUI thread.
    const bool hpf = m_hpfEnabled;
    const double b0 = m_b0, b1 = m_b1, b2 = m_b2;
    const double a1 = m_a1, a2 = m_a2, z1 = m_z1, z2 = m_z2;
    watcher->setFuture(QtConcurrent::run([wavPath, hpf, b0, b1, b2, a1, a2, z1, z2]() {
        return decodeWavFile(wavPath, hpf, b0, b1, b2, a1, a2, z1, z2);
    }));
    return QString();
}

void AudioCapture::onWavDecodeFinished()
{
    // QFutureWatcher<T> is not itself a Q_OBJECT, so qobject_cast<T> does not
    // compile here. Sender is always the single watcher we created.
    if (sender() != m_decodeWatcher) return;
    auto *watcher = static_cast<QFutureWatcher<WavDecodeResult> *>(sender());
    const WavDecodeResult result = watcher->future().result();
    watcher->deleteLater();
    if (m_decodeWatcher == watcher) m_decodeWatcher = nullptr;
    emit fileAnalysisBusyChanged();

    if (!result.ok) {
        emit fileAnalysisFinished(false, result.error);
        return;
    }
    if (result.samples.size() < m_chunkLen) {
        emit fileAnalysisFinished(false, tr("File is shorter than 3 s"));
        return;
    }
    m_z1 = result.z1;
    m_z2 = result.z2;
    m_fileAudio = result.samples;
    m_fileOffset = 0;
    m_fileActive = true;
    emit fileAnalysisFinished(true, tr("Analysing %1").arg(m_currentFilePath));
    emitNextFileChunk();
}

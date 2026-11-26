#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>

#include <cstdint>
#include <vector>

/*!
 * A snapshot of interleaved float PCM data covering a window of audio.
 * Mirrors the subset of Fooyin's VisualisationSession::PcmWindow that the
 * oscilloscope rendering needs.
 */
struct PcmWindow
{
    std::vector<float> samples;
    int channelCount{0};
    int frameCount{0};

    [[nodiscard]] size_t sampleCount() const
    {
        if(frameCount <= 0 || channelCount <= 0) {
            return 0;
        }
        return static_cast<size_t>(frameCount) * static_cast<size_t>(channelCount);
    }

    [[nodiscard]] bool isValid() const
    {
        return frameCount > 0 && channelCount > 0 && sampleCount() <= samples.size();
    }
};

/*!
 * Captures live system audio (the default output sink's monitor) via PipeWire's
 * @c pw-record and serves it to the oscilloscope as PCM windows.
 *
 * This is a standalone replacement for Fooyin's engine-backed VisualisationService.
 */
class PcmSource : public QObject
{
    Q_OBJECT

public:
    explicit PcmSource(QObject* parent = nullptr);
    ~PcmSource() override;

    void start();
    void stop();

    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] QString errorString() const { return m_error; }

    int sampleRate() const { return m_sampleRate; }
    int channelCount() const { return m_channelCount; }

    /*! Fill @p window with the most recent @p durationMs of interleaved samples. */
    bool fillWindow(PcmWindow& window, uint64_t endTimeMs, uint64_t durationMs);

private slots:
    void readAudio();
    void handleFinished();

private:
    void appendSamples(const char* data, qint64 length);
    [[nodiscard]] QString resolveSinkSerial() const;
    [[nodiscard]] static QString runCommand(const QString& program, const QStringList& args);

    QProcess* m_process{nullptr};
    QByteArray m_pending;
    QString m_error;

    int m_sampleRate{48000};
    int m_channelCount{2};

    // Ring buffer of interleaved samples.
    std::vector<float> m_ring;
    size_t m_capacity{0};
    size_t m_write{0};
    size_t m_written{0};
};

#include "pcmsource.h"

#include <QRegularExpression>
#include <QStringList>

#include <cmath>
#include <cstring>

using namespace Qt::StringLiterals;

PcmSource::PcmSource(QObject* parent)
    : QObject{parent}
{
    // Keep ~2 seconds of audio in the ring buffer.
    m_capacity = static_cast<size_t>(m_sampleRate) * static_cast<size_t>(m_channelCount) * 2;
    m_ring.assign(m_capacity, 0.0F);
}

PcmSource::~PcmSource()
{
    stop();
}

void PcmSource::start()
{
    if(m_process) {
        return;
    }

    m_error.clear();

    const QString serial = resolveSinkSerial();
    if(serial.isEmpty()) {
        m_error = tr("Could not find an audio output sink (is PipeWire running?)");
        return;
    }

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_process, &QProcess::readyRead, this, &PcmSource::readAudio);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            &PcmSource::handleFinished);

    const QStringList args{u"--target"_s,
                           serial,
                           u"--rate"_s,
                           QString::number(m_sampleRate),
                           u"--channels"_s,
                           QString::number(m_channelCount),
                           u"--format"_s,
                           u"f32"_s,
                           u"-a"_s,
                           u"-"_s};

    m_process->start(u"pw-record"_s, args);
    if(!m_process->waitForStarted(3000)) {
        m_error = m_process->errorString();
        m_process->deleteLater();
        m_process = nullptr;
    }
}

void PcmSource::stop()
{
    if(!m_process) {
        return;
    }

    m_process->disconnect(this);
    if(m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    m_process->deleteLater();
    m_process = nullptr;
}

bool PcmSource::isRunning() const
{
    return m_process && m_process->state() == QProcess::Running;
}

void PcmSource::readAudio()
{
    if(!m_process) {
        return;
    }
    const QByteArray data = m_process->readAllStandardOutput();
    appendSamples(data.constData(), data.size());
}

void PcmSource::handleFinished()
{
    if(m_process) {
        if(m_error.isEmpty()) {
            m_error = tr("pw-record exited (code %1)").arg(m_process->exitCode());
        }
        m_process->deleteLater();
        m_process = nullptr;
    }
}

void PcmSource::appendSamples(const char* data, qint64 length)
{
    if(!data || length <= 0 || m_capacity == 0) {
        return;
    }

    m_pending.append(data, length);

    const qint64 complete = m_pending.size() - (m_pending.size() % 4);
    if(complete <= 0) {
        return;
    }

    const char* raw = m_pending.constData();
    for(qint64 offset{0}; offset + 4 <= complete; offset += 4) {
        float value{0.0F};
        std::memcpy(&value, raw + offset, 4);

        m_ring[m_write] = value;
        m_write         = (m_write + 1) % m_capacity;
        if(m_written < m_capacity) {
            ++m_written;
        }
    }

    m_pending.remove(0, complete);
}

bool PcmSource::fillWindow(PcmWindow& window, uint64_t /*endTimeMs*/, uint64_t durationMs)
{
    if(m_capacity == 0 || durationMs == 0) {
        return false;
    }

    int frameCount = static_cast<int>(std::llround(static_cast<double>(durationMs) * m_sampleRate / 1000.0));
    if(frameCount <= 0) {
        return false;
    }

    size_t needed = static_cast<size_t>(frameCount) * static_cast<size_t>(m_channelCount);
    if(needed > m_capacity) {
        frameCount = static_cast<int>(m_capacity / static_cast<size_t>(m_channelCount));
        needed     = static_cast<size_t>(frameCount) * static_cast<size_t>(m_channelCount);
    }

    if(m_written < needed) {
        return false; // Not enough audio captured yet.
    }

    window.channelCount = m_channelCount;
    window.frameCount   = frameCount;
    window.samples.resize(needed);

    const size_t start = (m_write + m_capacity - needed) % m_capacity;
    for(size_t i{0}; i < needed; ++i) {
        window.samples[i] = m_ring[(start + i) % m_capacity];
    }

    return true;
}

QString PcmSource::runCommand(const QString& program, const QStringList& args)
{
    QProcess process;
    process.start(program, args);
    if(!process.waitForFinished(3000)) {
        return {};
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

QString PcmSource::resolveSinkSerial() const
{
    const QString meta = runCommand(u"pw-metadata"_s, {u"-n"_s, u"metadata"_s});

    QString defaultName;
    static const QRegularExpression defaultSinkRe{u"default\\.audio\\.sink.*?\"name\"\\s*:\\s*\"([^\"]+)\""_s};
    if(const auto match = defaultSinkRe.match(meta); match.hasMatch()) {
        defaultName = match.captured(1);
    }

    const QString nodes = runCommand(u"pw-cli"_s, {u"ls"_s, u"Node"_s});

    QString fallback;
    QString chosen;
    QString currentName;
    int currentSerial{-1};
    bool currentIsSink{false};

    const auto flush = [&]() {
        if(currentIsSink && currentSerial >= 0) {
            const auto serial = QString::number(currentSerial);
            if(!defaultName.isEmpty() && currentName == defaultName) {
                chosen = serial;
            }
            else if(fallback.isEmpty()) {
                fallback = serial;
            }
        }
        currentIsSink = false;
        currentName.clear();
        currentSerial = -1;
    };

    const QStringList lines = nodes.split('\n', Qt::SkipEmptyParts);
    for(const QString& raw : lines) {
        const QString line = raw.trimmed();

        if(line.startsWith(u"id "_s) && line.contains(u", type "_s)) {
            flush();
            const int comma = line.indexOf(',');
            bool ok{false};
            const int serial = line.mid(3, comma - 3).trimmed().toInt(&ok);
            currentSerial    = ok ? serial : -1;
        }
        else if(line.startsWith(u"node.name"_s)) {
            const int equals = line.indexOf('=');
            const int open   = line.indexOf('"', equals + 1);
            const int close  = line.indexOf('"', open + 1);
            if(open >= 0 && close > open) {
                currentName = line.mid(open + 1, close - open - 1);
            }
        }
        else if(line.startsWith(u"media.class"_s) && line.contains(u"Audio/Sink"_s)) {
            currentIsSink = true;
        }
    }
    flush();

    if(!chosen.isEmpty()) {
        return chosen;
    }
    return fallback;
}

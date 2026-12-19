#pragma once

#include <QIODevice>
#include <QVector>

class WaveformStream final : public QObject
{
    Q_OBJECT
public:
    struct Sample
    {
        double timeSeconds = 0.0;
        double temperatureC = 0.0;
        quint8 validMask = 0;
        QVector<float> values;
    };

    bool running() const { return m_waveRunning; }
    bool startPending() const { return m_waveStartPending; }
    quint8 encoderMask() const { return m_waveEncoderMask; }
    const QVector<quint16> &channelIds() const { return m_waveActiveChannelIds; }
    double lastTime() const { return m_waveLastTime; }
    quint32 droppedSamples() const { return m_waveDroppedSamples; }

    void query();
    void start(const QVector<quint16> &ids);
    void reconfigure(const QVector<quint16> &ids);
    void stop(bool sendCommand);
    void clear();
    // Called on the existing render cadence, before export and before changing routes.
    void publishPending();

signals:
    void encoderMaskReceived();
    void channelsChanged();
    void configurationReceived(bool encoderMaskChanged);
    void batchReady(const QVector<WaveformStream::Sample> &samples, const QVector<quint16> &channelIds);

private:
    friend class DeviceSession;
    explicit WaveformStream(QIODevice &transport, const bool &suspended);
    void handleConfig(quint8 seq, quint8 status, const QByteArray &payload);
    void handleData(const QByteArray &payload);
    bool available() const { return !m_suspended && m_transport.isOpen(); }
    void resetSegment();

    QIODevice &m_transport;
    const bool &m_suspended;
    QVector<Sample> m_pendingWaveSamples;
    QVector<quint16> m_waveActiveChannelIds;
    quint8 m_waveProtocolSeq = 0;
    quint8 m_waveStartSeq = 0;
    quint16 m_waveExpectedSampleId = 0;
    quint32 m_waveDroppedSamples = 0;
    quint8 m_waveEncoderMask = 0x02;
    bool m_waveRunning = false;
    bool m_waveStartPending = false;
    bool m_waveSegmentStarted = false;
    bool m_waveHaveExpectedSampleId = false;
    quint32 m_waveSegmentTimestampBaseUs = 0;
    double m_waveElapsedOffset = 0.0;
    double m_waveLastTime = 0.0;
};

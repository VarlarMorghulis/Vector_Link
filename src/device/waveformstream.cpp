#include "waveformstream.h"
#include "vectorlinkprotocol.h"

#include <utility>

WaveformStream::WaveformStream(QIODevice &transport, const bool &suspended)
    : m_transport(transport)
    , m_suspended(suspended)
{
}

void WaveformStream::query()
{
    if (available()) {
        m_transport.write(VectorLinkProtocol::buildStreamQueryFrame(++m_waveProtocolSeq));
    }
}

void WaveformStream::resetSegment()
{
    m_waveSegmentStarted = false;
    m_waveHaveExpectedSampleId = false;
}

void WaveformStream::start(const QVector<quint16> &ids)
{
    if (!available()) {
        return;
    }
    const QByteArray frame = VectorLinkProtocol::buildStreamStartFrame(ids, ++m_waveProtocolSeq);
    if (frame.isEmpty()) {
        return;
    }
    m_waveStartSeq = m_waveProtocolSeq;
    m_waveStartPending = true;
    resetSegment();
    m_transport.write(frame);
}

void WaveformStream::stop(bool sendCommand)
{
    if (sendCommand && available() && (m_waveRunning || m_waveStartPending)) {
        m_transport.write(VectorLinkProtocol::buildStreamStopFrame(++m_waveProtocolSeq));
    }
    m_waveRunning = false;
    m_waveStartPending = false;
    m_waveElapsedOffset = m_waveLastTime;
    resetSegment();
    m_pendingWaveSamples.clear();
}

void WaveformStream::clear()
{
    m_pendingWaveSamples.clear();
    m_waveElapsedOffset = 0.0;
    m_waveLastTime = 0.0;
    resetSegment();
}

void WaveformStream::reconfigure(const QVector<quint16> &ids)
{
    if (m_waveRunning && available()) {
        m_waveElapsedOffset = m_waveLastTime;
        resetSegment();
        start(ids);
    }
}

void WaveformStream::handleConfig(quint8 seq, quint8 status, const QByteArray &payload)
{
    VectorLinkProtocol::StreamConfig config;
    if (!VectorLinkProtocol::parseStreamConfigPayload(payload, &config)) {
        return;
    }

    const quint8 previousMask = m_waveEncoderMask;
    m_waveEncoderMask = config.encoderMask;
    emit encoderMaskReceived();

    if (m_waveStartPending && seq == m_waveStartSeq) {
        m_waveStartPending = false;
        if (config.channelIds.isEmpty()) {
            m_waveRunning = false;
        } else {
            // A rejected change can still report the previously active channels.
            publishPending();
            m_waveActiveChannelIds = config.channelIds;
            emit channelsChanged();
            m_waveRunning = true;
            if (status == 0 && config.accepted) {
                resetSegment();
            }
        }
    }
    emit configurationReceived(previousMask != m_waveEncoderMask);
}

void WaveformStream::handleData(const QByteArray &payload)
{
    if (!m_waveRunning) {
        return;
    }

    VectorLinkProtocol::StreamSample sample;
    if (!VectorLinkProtocol::parseStreamDataPayload(payload, &sample) ||
        sample.values.size() != m_waveActiveChannelIds.size()) {
        return;
    }

    if (m_waveHaveExpectedSampleId && sample.sampleId != m_waveExpectedSampleId) {
        m_waveDroppedSamples += quint16(sample.sampleId - m_waveExpectedSampleId);
    }
    m_waveExpectedSampleId = quint16(sample.sampleId + 1U);
    m_waveHaveExpectedSampleId = true;

    if (!m_waveSegmentStarted) {
        m_waveSegmentTimestampBaseUs = sample.timestampUs;
        m_waveSegmentStarted = true;
    }
    const quint32 deltaUs = sample.timestampUs - m_waveSegmentTimestampBaseUs;

    Sample pending;
    pending.timeSeconds = m_waveElapsedOffset + double(deltaUs) / 1000000.0;
    pending.temperatureC = sample.temperatureC;
    pending.validMask = sample.validMask;
    pending.values = std::move(sample.values);
    m_waveLastTime = pending.timeSeconds;
    m_pendingWaveSamples.append(std::move(pending));
}

void WaveformStream::publishPending()
{
    if (m_pendingWaveSamples.isEmpty()) {
        return;
    }
    QVector<Sample> samples;
    samples.swap(m_pendingWaveSamples);
    const auto ids = m_waveActiveChannelIds;
    emit batchReady(samples, ids);
}

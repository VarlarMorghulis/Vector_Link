#include "vectorlinkprotocol.h"

#include <cstring>

namespace {
constexpr quint8 Sof0 = 0xA5;
constexpr quint8 Sof1 = 0x5A;
constexpr quint8 HeaderField = 0x18;
constexpr quint8 FlagAckReq = 0x08;

void appendU16(QByteArray *data, quint16 value)
{
    data->append(char(value & 0xFF));
    data->append(char((value >> 8) & 0xFF));
}

void appendU32(QByteArray *data, quint32 value)
{
    data->append(char(value & 0xFF));
    data->append(char((value >> 8) & 0xFF));
    data->append(char((value >> 16) & 0xFF));
    data->append(char((value >> 24) & 0xFF));
}

quint16 readU16(const QByteArray &data, int offset)
{
    return quint16(quint8(data.at(offset))) |
           (quint16(quint8(data.at(offset + 1))) << 8);
}

quint32 readU32(const QByteArray &data, int offset)
{
    return quint32(quint8(data.at(offset))) |
           (quint32(quint8(data.at(offset + 1))) << 8) |
           (quint32(quint8(data.at(offset + 2))) << 16) |
           (quint32(quint8(data.at(offset + 3))) << 24);
}

float readFloat32(const QByteArray &data, int offset)
{
    const quint32 raw = readU32(data, offset);
    float value = 0.0f;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}
}

namespace VectorLinkProtocol {

quint16 crc16Ccitt(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (const char byte : data) {
        crc ^= quint16(quint8(byte)) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x8000) {
                crc = quint16((crc << 1) ^ 0x1021);
            } else {
                crc = quint16(crc << 1);
            }
        }
    }
    return crc;
}

QByteArray buildFrame(quint8 frameType,
                      quint8 op,
                      const QByteArray &payload,
                      bool ackReq,
                      quint8 seq)
{
    QByteArray frame;
    frame.reserve(10 + payload.size());
    frame.append(char(Sof0));
    frame.append(char(Sof1));
    frame.append(char(HeaderField));
    frame.append(char((frameType << 4) | (ackReq ? FlagAckReq : 0)));
    frame.append(char(seq));
    frame.append(char(payload.size()));
    frame.append(char(op));
    frame.append(char(0));
    frame.append(payload);

    const quint16 crc = crc16Ccitt(frame.mid(2));
    appendU16(&frame, crc);
    return frame;
}

QByteArray buildWriteParamFrame(quint16 paramId, float value, quint8 seq, bool ackReq)
{
    QByteArray payload;
    payload.reserve(6);
    appendU16(&payload, paramId);

    quint32 raw = 0;
    static_assert(sizeof(raw) == sizeof(value), "float32 payload requires 32-bit float");
    std::memcpy(&raw, &value, sizeof(raw));
    appendU32(&payload, raw);

    return buildFrame(FrameTypeParam, OpParamWriteOne, payload, ackReq, seq);
}

QByteArray buildReadParamFrame(quint16 paramId, quint8 seq)
{
    QByteArray payload;
    payload.reserve(2);
    appendU16(&payload, paramId);
    return buildFrame(FrameTypeParam, OpParamReadOne, payload, false, seq);
}

QByteArray buildSaveParamFrame(quint8 seq)
{
    return buildFrame(FrameTypeParam, OpParamSave, QByteArray(), true, seq);
}

QByteArray buildStreamStartFrame(const QVector<quint16> &channelIds, quint8 seq)
{
    if (channelIds.isEmpty() || channelIds.size() > StreamMaxChannels) {
        return {};
    }
    for (int i = 0; i < channelIds.size(); ++i) {
        if (channelIds.indexOf(channelIds.at(i)) != i) {
            return {};
        }
    }

    QByteArray payload;
    payload.reserve(4 + channelIds.size() * 2);
    appendU16(&payload, StreamPeriodUs);
    payload.append(char(channelIds.size()));
    payload.append(char(0));
    for (const quint16 id : channelIds) {
        appendU16(&payload, id);
    }
    return buildFrame(FrameTypeStreamConfig, OpStreamStart, payload, true, seq);
}

QByteArray buildStreamStopFrame(quint8 seq)
{
    return buildFrame(FrameTypeStreamConfig, OpStreamStop, QByteArray(), true, seq);
}

QByteArray buildStreamQueryFrame(quint8 seq)
{
    return buildFrame(FrameTypeStreamConfig, OpStreamQuery, QByteArray(), true, seq);
}

bool parseStreamConfigPayload(const QByteArray &payload, StreamConfig *config)
{
    if (!config || payload.size() < 8) {
        return false;
    }

    const int count = quint8(payload.at(1));
    if (count > StreamMaxChannels || payload.size() != 8 + count * 2) {
        return false;
    }

    StreamConfig parsed;
    parsed.accepted = quint8(payload.at(0)) != 0;
    parsed.actualPeriodUs = readU16(payload, 2);
    parsed.encoderMask = quint8(payload.at(4));
    parsed.featureFlags = quint8(payload.at(5));
    parsed.channelIds.reserve(count);
    for (int i = 0; i < count; ++i) {
        parsed.channelIds.append(readU16(payload, 8 + i * 2));
    }
    *config = parsed;
    return true;
}

bool parseStreamDataPayload(const QByteArray &payload, StreamSample *sample)
{
    if (!sample || payload.size() < 12) {
        return false;
    }

    const int count = quint8(payload.at(7));
    if (count > StreamMaxChannels || payload.size() != 12 + count * 4) {
        return false;
    }

    StreamSample parsed;
    parsed.sampleId = readU16(payload, 0);
    parsed.timestampUs = readU32(payload, 2);
    parsed.validMask = quint8(payload.at(6));
    parsed.temperatureC = readFloat32(payload, 8);
    parsed.values.reserve(count);
    for (int i = 0; i < count; ++i) {
        parsed.values.append(readFloat32(payload, 12 + i * 4));
    }
    *sample = parsed;
    return true;
}

QByteArray buildSweepStartFrame(quint8 mode, quint8 flags, quint8 seq)
{
    QByteArray payload;
    payload.reserve(2);
    payload.append(char(mode));
    payload.append(char(flags));
    return buildFrame(FrameTypeSweep, OpSweepStart, payload, true, seq);
}

QByteArray buildSweepStopFrame(quint8 seq)
{
    return buildFrame(FrameTypeSweep, OpSweepStop, QByteArray(), true, seq);
}

bool parseSweepConfigPayload(const QByteArray &payload, SweepStatus *status)
{
    if (!status || payload.size() != 10) {
        return false;
    }

    SweepStatus parsed;
    parsed.accepted = quint8(payload.at(0)) != 0;
    parsed.mode = quint8(payload.at(1));
    parsed.state = quint8(payload.at(2));
    parsed.rejection = SweepRejection(quint8(payload.at(3)));
    parsed.pointCount = readU16(payload, 4);
    parsed.fStartHz = readFloat32(payload, 6);
    *status = parsed;
    return true;
}

bool parseSweepResultPayload(const QByteArray &payload, SweepPoint *point)
{
    if (!point || (payload.size() != 16 && payload.size() != 17)) {
        return false;
    }

    SweepPoint parsed;
    parsed.pointIndex = quint8(payload.at(0));
    parsed.mode = quint8(payload.at(1));
    parsed.totalPoints = readU16(payload, 2);
    parsed.freqHz = readFloat32(payload, 4);
    parsed.gainDb = readFloat32(payload, 8);
    parsed.phaseDeg = readFloat32(payload, 12);
    parsed.satFlags = (payload.size() >= 17) ? quint8(payload.at(16)) : 0;
    *point = parsed;
    return true;
}

bool parseSweepDonePayload(const QByteArray &payload, SweepDone *done)
{
    if (!done || payload.size() != 4) {
        return false;
    }

    SweepDone parsed;
    parsed.reason = quint8(payload.at(0));
    parsed.pointsReported = quint8(payload.at(1));
    *done = parsed;
    return true;
}

} // namespace VectorLinkProtocol

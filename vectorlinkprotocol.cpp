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

} // namespace VectorLinkProtocol

#ifndef VECTORLINKPROTOCOL_H
#define VECTORLINKPROTOCOL_H

#include <QByteArray>
#include <QtGlobal>

namespace VectorLinkProtocol {

constexpr quint8 FrameTypeParam = 0x1;
constexpr quint8 OpParamReadOne = 0x01;
constexpr quint8 OpParamReadOneResp = 0x02;
constexpr quint8 OpParamWriteOne = 0x03;

quint16 crc16Ccitt(const QByteArray &data);
QByteArray buildFrame(quint8 frameType,
                      quint8 op,
                      const QByteArray &payload,
                      bool ackReq,
                      quint8 seq);
QByteArray buildWriteParamFrame(quint16 paramId, float value, quint8 seq);
QByteArray buildReadParamFrame(quint16 paramId, quint8 seq);

} // namespace VectorLinkProtocol

#endif // VECTORLINKPROTOCOL_H

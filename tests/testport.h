#pragma once
#include "vectorlinkprotocol.h"
#include <QIODevice>
#include <functional>
#include <algorithm>
#include <cstring>

namespace
{
using namespace VectorLinkProtocol;

// Sequential duplex transport. Writes never appear in the receive buffer.
class TestPort : public QIODevice
{
public:
    TestPort() { open(ReadWrite | Unbuffered); }

    bool isSequential() const override { return true; }

    qint64 bytesAvailable() const override { return rx.size() + QIODevice::bytesAvailable(); }

    void receive(const QByteArray &bytes)
    {
        rx.append(bytes);
        emit readyRead();
    }

    QVector<QByteArray> sent;
    std::function<void(QByteArray)> respond;

private:
    QByteArray rx;

    qint64 readData(char *data, qint64 size) override
    {
        const auto count = std::min<qint64>(size, rx.size());
        std::memcpy(data, rx.constData(), count);
        rx.remove(0, count);
        return count;
    }

    qint64 writeData(const char *data, qint64 size) override
    {
        const QByteArray frame(data, int(size));
        sent.append(frame);
        if (respond) {
            respond(frame);
        }
        return size;
    }
};

QByteArray reply(quint8 type, quint8 op, quint8 seq, const QByteArray &payload, quint8 status = 0)
{
    auto frame = buildFrame(type, op, payload, false, seq);
    frame[3] = char(quint8(frame.at(3)) | 0x04);
    frame[7] = char(status);
    const auto crc = crc16Ccitt(frame.mid(2, 6 + payload.size()));
    frame[frame.size() - 2] = char(crc);
    frame[frame.size() - 1] = char(crc >> 8);
    return frame;
}

QByteArray param(quint8 op, quint8 seq, quint16 id, float value, quint8 status = 0)
{
    return reply(FrameTypeParam, op, seq, buildWriteParamFrame(id, value, 0).mid(8, 6), status);
}

}

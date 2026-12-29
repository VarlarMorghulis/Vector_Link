#include "demodevice.h"
#include "parameter_catalog.h"
#include "vectorlinkprotocol.h"

#include <QDataStream>
#include <QtEndian>
#include <cmath>
#include <cstring>
#include <complex>

using namespace VectorLinkProtocol;
namespace {
constexpr double Tau = 6.283185307179586;
constexpr int TickMs = 10;

struct Payload : QByteArray
{
    QDataStream out;
    Payload() : out(this, QIODevice::WriteOnly)
    {
        out.setByteOrder(QDataStream::LittleEndian);
        out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    }
};
}

DemoDevice::DemoDevice()
{
    for (const auto &d : VectorLinkParameters::all()) {
        if (d.id >= 0x8000) continue;
        const QString text = QString::fromUtf8(d.defaultValue);
        m_values[d.id] = text == "enable" ? 1.f : text.toFloat();
    }
    m_values[0x101] = 105;
    m_values[0x102] = 60;
    m_values[0x103] = 65;
    m_values[0x104] = 3.2f;
    m_values[0x107] = m_values[0x10c] = 1;
    m_values[0x11f] = 1000;
    m_values[0x156] = 0;
    m_values[0] = m_values[0x4c] = 0;
    open(ReadWrite | Unbuffered);
    connect(&m_timer, &QTimer::timeout, this, &DemoDevice::tick);
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.start(TickMs);
}

qint64 DemoDevice::readData(char *dst, qint64 size)
{
    const auto n = qMin(size, qint64(m_rx.size()));
    std::memcpy(dst, m_rx.constData(), n);
    m_rx.remove(0, n);
    return n;
}

void DemoDevice::reply(quint8 type, quint8 op, quint8 seq, const QByteArray &payload, quint8 status)
{
    auto frame = buildFrame(type, op, payload, false, seq);
    frame[3] = char((type << 4) | 4 | (status ? 2 : 0));
    frame[7] = char(status);
    qToLittleEndian(crc16Ccitt(frame.mid(2, frame.size() - 4)), frame.data() + frame.size() - 2);
    m_rx += frame;
    emit readyRead();
}

void DemoDevice::setMode(int mode)
{
    m_preview = false;
    if (mode == 7) m_position = 0;
    if (mode == 6) m_values[0x156] = 1.f;
    else if (mode == 5) m_values[0x156] = 0.f;
    m_values[0] = mode > 6 ? 0 : mode;
    m_autoStop = (mode >= 4 && mode <= 6) ? 1500 : 0;
    if (m_values[0] == 0 && m_points) finishSweep(SweepDoneStopped);
}

qint64 DemoDevice::writeData(const char *data, qint64 size)
{
    // DeviceSession submits one complete frame per write.
    if (size < 10 || size != 10 + quint8(data[5])) return -1;
    const quint8 op = data[6], seq = data[4];
    const auto payload = QByteArray::fromRawData(data + 8, size - 10);
    const auto u16 = [&](int pos) { return qFromLittleEndian<quint16>(payload.constData() + pos); };
    if ((op == OpParamReadOne && payload.size() == 2) || (op == OpParamWriteOne && payload.size() == 6)) {
        const quint16 id = u16(0);
        const bool write = op == OpParamWriteOne;
        quint8 status = m_values.contains(id) ? 0 : 5;
        if (write && !status) {
            const auto bits = qFromLittleEndian<quint32>(data + 10);
            float v;
            std::memcpy(&v, &bits, sizeof(v));
            if (!std::isfinite(v) || id == 0x4c || id == 0x156 || (id == 0 && (v < 0 || v > 10 || v != std::trunc(v))))
                status = 6;
            else if (id == 0)
                setMode(int(v));
            else
                m_values[id] = v;
        }
        if (!write || (data[3] & 8))
            reply(FrameTypeParam, write ? OpParamWriteOneResp : OpParamReadOneResp, seq,
                buildWriteParamFrame(id, m_values.value(id), 0).mid(8, 6), status);
    } else if (op == OpStreamStart || op == OpStreamStop || op == OpStreamQuery) {
        if (op == OpStreamStart) {
            if (payload.size() < 4 || quint8(payload[2]) > StreamMaxChannels
                || payload.size() != 4 + 2 * quint8(payload[2])) return -1;
            m_channels.clear();
            for (int i = 4; i < payload.size(); i += 2) m_channels << u16(i);
        } else if (op == OpStreamStop) {
            m_channels.clear();
        }
        Payload p;
        const quint8 encoders = (m_values.value(0x105) ? 1 : 0) | (m_values.value(0x10a) ? 2 : 0);
        p.out << quint8(1) << quint8(m_channels.size()) << StreamPeriodUs << encoders << quint8(0) << quint16(0);
        for (auto id : std::as_const(m_channels)) p.out << id;
        reply(FrameTypeStreamConfig, OpStreamConfigResp, seq, p);
    } else if (op == OpSweepStart && payload.size() == 2) {
        m_sweepMode = payload[0];
        m_index = 0;
        const int base = m_sweepMode == SweepModeSpeed ? 0x14d : 0x148;
        m_points = int(qBound(2.f, m_values.value(base + 2), 64.f));
        QTimer::singleShot(0, this, [this, seq, base] {
            if (!m_points) return;
            Payload p;
            p.out << quint8(1) << m_sweepMode << quint8(1) << quint8(0)
                  << quint16(m_points) << m_values.value(base);
            reply(FrameTypeSweep, OpSweepConfigResp, seq, p);
        });
    } else if (op == OpSweepStop && m_points) {
        QTimer::singleShot(0, this, [this] { if (m_points) finishSweep(SweepDoneStopped); });
    }
    return size;
}

void DemoDevice::finishSweep(quint8 reason)
{
    m_points = 0;
    Payload p;
    p.out << reason << quint8(m_index) << quint16(0);
    reply(FrameTypeSweep, OpSweepDone, 0, p);
}

void DemoDevice::sweepPoint()
{
    const bool speed = m_sweepMode == SweepModeSpeed;
    const int base = speed ? 0x14d : 0x148;
    const double start = m_values.value(base), end = m_values.value(base + 1);
    if (start <= 0 || end <= start) {
        finishSweep(SweepDoneFault);
        return;
    }
    const double f = start * std::pow(end / start, double(m_index) / (m_points - 1));
    // Illustrative closed-loop second-order response, not measured plant data.
    const double x = f / (speed ? 25. : 420.);
    const auto h = 1. / std::complex<double>(1 - x * x, 1.28 * x);
    Payload p;
    p.out << quint8(m_index) << m_sweepMode << quint16(m_points) << float(f)
          << float(20 * std::log10(std::abs(h))) << float(360 * std::arg(h) / Tau) << quint8(0);
    reply(FrameTypeSweep, OpSweepResult, 0, p);
    if (++m_index >= m_points) finishSweep(SweepDoneCompleted);
}

void DemoDevice::step()
{
    const double t = ++m_time / 1000.;
    const int mode = int(m_values.value(0));
    double target = 0;
    if (m_preview) target = 0.95 * std::sin(Tau * t / 2.5);
    else if (mode == 1) target = 1.8 * m_values.value(0x135);
    else if (mode == 2) target = m_values.value(0x129);
    else if (mode == 3) target = 8. * (m_values.value(0x12f) - m_position);
    const double limit = qAbs(m_values.value(0x11b));
    m_reference = qBound(-limit, target, limit);
    m_speed += (m_reference - m_speed) * 0.014;
    m_position += m_speed * 0.001;
    const double current = mode == 1 ? m_values.value(0x135)
        : 3. * (m_reference - m_speed) + 0.45 * m_speed;
    m_iq += (current - m_iq) * 0.15;
}

float DemoDevice::value(quint16 id) const
{
    const double turns = m_position * qMax(1.f, m_values.value(0x100));
    switch (id) {
    case 0x30: case 0x32: case 0x34:
        return float(m_iq * std::sin(Tau * (turns - (id - 0x30) / 6.)));
    case 0x36: return float(0.01 * std::sin(m_time * 0.07));
    case 0x38: return float(m_iq);
    case 0x02: return m_values.value(0x135);
    case 0x04: return float(m_reference);
    case 0x06: return m_values.value(0x12f);
    case 0x2c: return float(24. + 0.04 * std::sin(m_time * 0.11));
    case 0x3a: case 0x3e: case 0x60: return float(m_speed);
    case 0x3c: case 0x40: return float(m_position);
    case 0x5c: case 0x5e: case 0x62: return float(turns - std::floor(turns));
    default: return m_values.value(id);
    }
}

void DemoDevice::tick()
{
    if (!isOpen()) return;
    if (m_autoStop && (m_autoStop -= TickMs) == 0) {
        setMode(0);
        m_rx += buildFrame(FrameTypeEvent, OpStatusEvent, QByteArray(2, 0), false, 0);
    }
    for (int i = 0; i < TickMs; ++i) {
        step();
        if (m_channels.isEmpty()) continue;
        Payload p;
        p.out << m_sample++ << quint32(m_time * 1000) << quint8((1 << m_channels.size()) - 1)
              << quint8(m_channels.size()) << float(32. + qAbs(m_iq));
        for (auto id : std::as_const(m_channels)) p.out << value(id);
        m_rx += buildFrame(FrameTypeStreamData, OpStreamData, p, false, 0);
    }
    if (!m_rx.isEmpty()) emit readyRead();
    if (m_points && m_time % 100 == 0) sweepPoint();
}

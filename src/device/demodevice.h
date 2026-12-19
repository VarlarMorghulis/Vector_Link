#pragma once

#include <QHash>
#include <QIODevice>
#include <QTimer>

// In-memory firmware peer. No serial port or flash access.
class DemoDevice final : public QIODevice
{
public:
    DemoDevice();
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return m_rx.size() + QIODevice::bytesAvailable(); }

protected:
    qint64 readData(char *data, qint64 size) override;
    qint64 writeData(const char *data, qint64 size) override;

private:
    void reply(quint8 type, quint8 op, quint8 seq, const QByteArray &payload, quint8 status = 0);
    void tick();
    void step();
    float value(quint16 id) const;
    void setMode(int mode);
    void sweepPoint();
    void finishSweep(quint8 reason);

    QTimer m_timer;
    QByteArray m_rx;
    QHash<quint16, float> m_values;
    QList<quint16> m_channels;
    quint32 m_time = 0;
    quint16 m_sample = 0;
    double m_position = 0, m_speed = 0, m_iq = 0, m_reference = 0;
    bool m_preview = true;
    int m_autoStop = 0;
    int m_points = 0, m_index = 0;
    quint8 m_sweepMode = 0;
};

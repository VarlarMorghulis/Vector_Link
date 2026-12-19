#include "gainproposal.h"
#include "devicesession.h"
#include <cmath>

using namespace VectorLinkParameters;

const Descriptor *GainProposal::descriptor(int id)
{
    switch (id) {
    case MotorControlIdKp:
    case MotorControlIdKi:
    case MotorControlIqKp:
    case MotorControlIqKi:
    case MotorControlSpeedKp:
    case MotorControlSpeedKi:
    case MotorControlPosKp:
    case MotorControlPosKd:
        for (const auto &d : all())
            if (d.id == id)
                return &d;
    }
    return nullptr;
}

double GainProposal::ceiling(int id, double r, double ld, double lq)
{
    const auto *d = descriptor(id);
    if (!d)
        return -1;
    if (d->hasRange)
        return d->maximum;
    if (!(r > 0 && ld > 0 && lq > 0) || !std::isfinite(r + ld + lq))
        return -1;
    // FOC_UpdateCurrentPI uses H and ohm. The device reports uH and milliohm.
    const double omega = 2.0 * std::acos(-1.0) * 1500;
    if (id == MotorControlIdKp)
        return omega * ld * 1e-6;
    if (id == MotorControlIqKp)
        return omega * lq * 1e-6;
    return omega * r * 1e-3;
}

double GainProposal::readCeiling(DeviceSession &device, int id)
{
    const auto *d = descriptor(id);
    if (!d)
        return -1;
    if (d->hasRange)
        return d->maximum;
    float r, ld, lq;
    if (!device.readParameterValue(MotorControlMotorPhaseResistance, &r)
        || !device.readParameterValue(MotorControlMotorDInductance, &ld)
        || !device.readParameterValue(MotorControlMotorQInductance, &lq))
        return -1;
    return ceiling(id, r, ld, lq);
}

bool GainProposal::valid(double maximum) const
{
    const auto *d = descriptor(id);
    return d && std::isfinite(before) && std::isfinite(float(value)) && value >= d->minimum
        && value <= maximum && float(value) != before
        && QString::number(value, 'f', d->decimals).toDouble() == value;
}

QString GainProposal::apply(
    DeviceSession &dev, const std::function<bool()> &stillAllowed, float &readback) const
{
    const auto epoch = dev.statusEpoch();
    auto ready = [&] {
        return dev.available() && session == dev.generation() && !dev.exchangeActive()
            && dev.statusEpoch() == epoch && dev.mode() == 0 && dev.error() == 0 && stillAllowed();
    };
    if (!descriptor(id) || !ready())
        return QStringLiteral("当前状态不允许采纳");
    float mode, fault, baseline;
    if (!dev.readParameterValue(Mode, &mode) || mode != 0 || !dev.readParameterValue(Error, &fault)
        || fault != 0 || !ready())
        return QStringLiteral("未能确认停机且无故障");
    if (!valid(readCeiling(dev, id)) || !ready())
        return QStringLiteral("增益超限或电机参数无效");
    if (!dev.readParameterValue(id, &baseline) || baseline != before || !ready())
        return QStringLiteral("原值或设备状态变化，请重新诊断");
    float confirmed;
    if (!dev.sendParameterWriteConfirmed(id, float(value), &confirmed) || session != dev.generation()
        || !dev.available())
        return QStringLiteral("写入未确认，请核对设备值");
    if (!dev.readParameterValue(id, &readback) || session != dev.generation() || confirmed != float(value)
        || readback != confirmed)
        return QStringLiteral("回读未通过，请重新读取设备参数");
    return {};
}

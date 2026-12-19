#pragma once
#include "parameter_catalog.h"
#include <functional>

class DeviceSession;

struct GainProposal {
    quint16 id = 0;
    float before = 0;
    double value = 0;
    QString reason;
    quint64 session = 0;

    static const VectorLinkParameters::Descriptor *descriptor(int id);
    static double ceiling(int id, double resistanceMilliOhm, double ldMicroH, double lqMicroH);
    static double readCeiling(DeviceSession &device, int id);
    bool valid(double maximum) const;
    QString apply(DeviceSession &device, const std::function<bool()> &stillAllowed, float &readback) const;
};

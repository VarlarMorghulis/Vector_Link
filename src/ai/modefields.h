#pragma once
#include "parameter_catalog.h"
#include <QStringList>

namespace ModeFields
{
inline const QStringList &modes()
{
    static const QStringList names = { "current", "speed", "position", "motor_identification",
        "encoder_calibration", "anticogging_calibration", "sweep_id", "sweep_iq", "sweep_speed" };
    return names;
}

// Only editable fields from the debug and analysis pages, never command IDs,
// general protection thresholds, calibration outputs or measured channels.
inline const QVector<quint16> &ids(int page)
{
    static const QVector<QVector<quint16>> fields = { { 0x135, 0x124, 0x125, 0x126, 0x127, 0x128, 0x10f },
        { 0x129, 0x12a, 0x12b, 0x12c, 0x12d, 0x12e, 0x117, 0x10f },
        { 0x12f, 0x130, 0x12a, 0x12b, 0x131, 0x132, 0x133, 0x134, 0x117, 0x11b }, { 0x110, 0x113 }, { 0x110 },
        { 0x110, 0x12a, 0x12b },
        { 0x153, 0x154, 0x148, 0x149, 0x14a, 0x14b, 0x14c },
        { 0x144, 0x145, 0x148, 0x149, 0x14a, 0x14b, 0x14c },
        { 0x146, 0x147, 0x14d, 0x14e, 0x14f, 0x150, 0x151 } };
    static const QVector<quint16> empty;
    return page >= 0 && page < fields.size() ? fields[page] : empty;
}

inline const VectorLinkParameters::Descriptor *find(int page, const QString &field)
{
    for (const auto &d : VectorLinkParameters::all())
        if (d.editable && ids(page).contains(d.id)
            && !field.compare(QString::fromUtf8(d.name), Qt::CaseInsensitive))
            return &d;
    return nullptr;
}

inline QString syncKey(const VectorLinkParameters::Descriptor &d)
{
    if (d.id == 0x10f)
        return "Sensorless enable";
    if (d.id >= 0x144)
        return QString("analysis/%1").arg(d.id);
    return QString::fromUtf8(d.name).toLower();
}

inline bool binary(int id) { return id == 0x10f || id == 0x12c; }

inline int runningMode(int id) { return id == 0x135 ? 1 : id == 0x129 ? 2 : id == 0x12f ? 3 : 0; }
}

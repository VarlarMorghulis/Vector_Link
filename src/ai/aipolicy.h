#pragma once

#include <QSettings>

namespace AiPolicy
{
enum Permission { ReadOnly, Assist, Run };

inline int permissionLevel()
{
    QSettings settings;
    // Legacy level 2 allowed suggestions only. Never migrate it to motor control.
    const int old = settings.value("ai/permissionLevel", int(ReadOnly)).toInt();
    const int level = settings.value("ai/permissionLevelV2", old == 1 || old == 2 ? 1 : 0).toInt();
    return level >= ReadOnly && level <= Run ? level : ReadOnly;
}

inline int required(const QString &tool)
{
    if (tool == "vl_set_mode_parameter" || tool == "vl_set_current_ref" || tool == "vl_request_run"
        || tool == "vl_stop_run")
        return Run;
    if (tool == "vl_get_mode_fields" || tool == "vl_get_status" || tool == "vl_get_parameters"
        || tool == "vl_get_channels" || tool == "vl_query_waveform" || tool == "vl_get_bode"
        || tool == "vl_get_ui_state" || tool == "vl_report_diagnosis")
        return ReadOnly;
    return Assist;
}

inline bool permits(const QString &tool) { return permissionLevel() >= required(tool); }
}

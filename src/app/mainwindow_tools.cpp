#include "mainwindow.h"
#include "aipolicy.h"
#include "mcpbridge.h"
#include "modefields.h"
#include <QDateTime>
#include <QJsonArray>
#include <QScopedValueRollback>
#include <cmath>

namespace
{
QJsonObject failure(const QString &why) { return { { "error", why } }; }
}

QJsonObject MainWindow::callAiTool(const QString &name, const QJsonObject &args)
{
    if (!m_aiEnabled)
        return failure("AI access disabled");
    if (!AiPolicy::permits(name))
        return failure(AiPolicy::required(name) == AiPolicy::Run
                ? QStringLiteral("需要 L2 直接控制权限") : QStringLiteral("需要 L1 辅助操作权限"));
    if (m_aiBusy)
        return failure("Busy");
    QScopedValueRollback<bool> busy(m_aiBusy, true);
    const auto session = m_device.generation();
    auto readable = [&] {
        return m_aiEnabled && m_device.available() && !m_device.exchangeActive()
            && m_serialConnectionEstablished && !m_serialCloseInProgress && !m_firmwareUploadActive
            && !m_sweepRunning && m_paramUploadAllButton->isEnabled() && session == m_device.generation();
    };
    const auto &wave = m_device.waveform();
    if (name == "vl_get_mode_fields") {
        const int page = ModeFields::modes().indexOf(args.value("mode").toString());
        if (page < 0)
            return failure("Unknown mode");
        QJsonArray fields;
        for (const auto &d : VectorLinkParameters::all()) {
            if (!d.editable || !ModeFields::ids(page).contains(d.id))
                continue;
            QJsonObject info { { "field", d.name }, { "id", d.id }, { "unit", d.unit },
                { "decimals", d.decimals }, { "running_adjustment", ModeFields::runningMode(d.id) > 0 } };
            if (d.hasRange) {
                info["min"] = d.minimum;
                info["max"] = d.maximum;
            }
            if (ModeFields::binary(d.id)) {
                info["min"] = 0;
                info["max"] = 1;
            }
            if (d.outputLimitId)
                info["limit_id"] = d.outputLimitId;
            if (d.id == 0x130) {
                info["min"] = -1;
                info["max"] = 1;
            }
            if (d.id >= 0x124 && d.id <= 0x127)
                info["limit"] = "motor R/L, 1500 Hz";
            if (d.id == 0x146 || d.id == 0x147)
                info["limit_id"] = 0x11c;
            fields.append(info);
        }
        return { { "fields", fields }, { "permission_level", AiPolicy::permissionLevel() } };
    }
    if (name == "vl_get_status") {
        return { { "demo", m_demo }, { "connected", m_device.isOpen() }, { "mode", m_device.mode() },
            { "fault", m_device.error() }, { "streaming", wave.running() },
            { "dropped", int(wave.droppedSamples()) }, { "time_s", wave.lastTime() },
            { "sweeping", m_sweepRunning } };
    }
    if (name == "vl_get_parameters") {
        const auto ids = args.value("ids").toArray();
        if (!ids.isEmpty() && !readable())
            return failure("Device unavailable or busy");
        QJsonArray rows;
        for (const auto &d : VectorLinkParameters::all()) {
            if (d.id >= 0x8000 || (!ids.isEmpty() && !ids.contains(int(d.id))))
                continue;
            QJsonObject row { { "id", int(d.id) }, { "name", d.name }, { "unit", d.unit },
                { "decimals", d.decimals } };
            if (d.hasRange) {
                row.insert("min", d.minimum);
                row.insert("max", d.maximum);
            }
            if (!ids.isEmpty()) {
                float value;
                if (!readable() || !m_device.readParameterValue(d.id, &value) || !std::isfinite(value)
                    || !readable())
                    return failure("Read failed: " + QString::number(d.id));
                row.insert("value", value);
                if (GainProposal::descriptor(d.id)) {
                    const auto maximum = GainProposal::readCeiling(m_device, d.id);
                    if (maximum >= 0)
                        row.insert("proposal_max", maximum);
                }
            }
            rows.append(row);
        }
        if (!ids.isEmpty() && rows.size() != ids.size())
            return failure("Unknown or duplicate parameter ID");
        return { { "parameters", rows } };
    }
    if (name == "vl_get_channels") {
        ensureDebugPanelsCreated();
        QJsonArray rows;
        for (int a = 0; a < m_axes.size(); ++a) {
            const auto &axis = m_axes.at(a);
            for (const auto &ch : axis.channels) {
                QJsonObject row { { "key", ch.name }, { "name", ch.label }, { "unit", waveUnit(a, ch) },
                    { "visible", axis.plot->enabledChannels().contains(ch.name) } };
                if (ch.channelId) {
                    row.insert("id", int(ch.channelId));
                    row.insert("selected", m_selection.ids.contains(ch.channelId));
                } else {
                    for (const auto &m : std::as_const(m_math))
                        if (m.key == ch.name)
                            row.insert("expression", m.expression);
                }
                rows.append(row);
            }
        }
        return { { "channels", rows } };
    }
    if (name == "vl_query_waveform")
        return queryWaveform(args);
    if (name == "vl_get_bode") {
        if (!m_bodePlot || !m_bodePlot->hasData())
            return failure("No sweep data");
        QJsonObject result { { "count", int(m_bodePlot->frequencies().size()) },
            { "saturated", m_bodePlot->saturatedPointCount() } };
        double fc, pm, crossover;
        if (m_bodePlot->minus3dBFrequency(&fc))
            result["bandwidth_hz"] = fc;
        if (m_bodePlot->phaseMarginDeg(&pm, &crossover)) {
            result["margin_deg"] = pm;
            result["crossover_hz"] = crossover;
        }
        if (args.value("points").toBool()) {
            QJsonArray points;
            for (int i = 0; i < m_bodePlot->frequencies().size(); ++i)
                points.append(QJsonArray {
                    m_bodePlot->frequencies()[i], m_bodePlot->gainsDb()[i], m_bodePlot->phasesDeg()[i] });
            result.insert("hz_db_deg", points);
        }
        return result;
    }
    if (name == "vl_report_diagnosis") {
        const QString summary = args.value("summary").toString().trimmed();
        if (summary.isEmpty())
            return failure("Empty diagnosis");
        const QString evidence = args.value("evidence").toString().trimmed();
        m_diagnostics.prepend(QTime::currentTime().toString("HH:mm:ss   ") + (m_mcp ? m_mcp->clientName() : QString()) + "\n" + summary
            + (evidence.isEmpty() ? QString() : "\n" + evidence));
        while (m_diagnostics.size() > 30)
            m_diagnostics.removeLast();
        refreshAi();
        return { { "reported", true } };
    }
    if (name == "vl_propose_parameters") {
        const int id = args.value("id").toInt(-1);
        const auto *d = GainProposal::descriptor(id);
        if (!d || !readable())
            return failure("Unsupported gain or device unavailable");
        GainProposal p;
        p.session = session;
        p.id = id;
        p.reason = args.value("reason").toString().trimmed();
        p.value = args.value("value").toDouble();
        if (!m_device.readParameterValue(id, &p.before) || !readable()
            || float(args.value("before").toDouble()) != p.before)
            return failure("Baseline changed, read parameter again");
        if (!p.valid(GainProposal::readCeiling(m_device, id)) || !readable())
            return failure("Invalid gain, unchanged, too many decimals or motor model unavailable");
        ensureDebugPanelsCreated();
        for (auto *input : findChildren<QLineEdit *>())
            if (input->property("gainParamId").toInt() == id && input->hasFocus() && input->isModified())
                return failure("Manual edit in progress");
        if (!AiPolicy::permits(name))
            return failure("Permission changed");
        m_proposals.insert(id, p);
        refreshAi();
        return { { "pending_human_review", true }, { "name", d->name } };
    }
    return controlTool(name, args);
}

QJsonObject MainWindow::queryWaveform(const QJsonObject &args)
{
    m_device.waveform().publishPending();
    const auto last = m_device.waveform().lastTime();
    const double start = qMax(0., args.value("start").toDouble(qMax(0., last - 60)));
    const double end = args.value("end").toDouble(last);
    if (end < start)
        return failure("Invalid interval");
    const auto requested = args.value("channels").toArray();
    const int limit = qBound(0, args.value("max_points").toInt(), 128);
    QJsonObject data;
    // Reuse the same rolling history as CSV export. Do not duplicate the 1 kHz stream.
    for (int a = 0; a < m_axes.size(); ++a) {
        const auto &axis = m_axes.at(a);
        for (const auto &ch : axis.channels) {
            if (requested.isEmpty() ? !axis.plot->enabledChannels().contains(ch.name)
                                    : !requested.contains(ch.name))
                continue;
            auto samples = axis.plot->channelSnapshot(ch.name, start);
            while (!samples.isEmpty() && samples.last().time > end)
                samples.removeLast();
            if (samples.isEmpty())
                continue;
            double low = samples.first().value, high = low, sum = 0, squares = 0;
            for (const auto &s : std::as_const(samples)) {
                low = qMin(low, s.value);
                high = qMax(high, s.value);
                sum += s.value;
                squares += s.value * s.value;
            }
            const int n = samples.size();
            QJsonObject stats { { "unit", waveUnit(a, ch) }, { "n", n }, { "min", low }, { "max", high },
                { "mean", sum / n }, { "rms", std::sqrt(squares / n) }, { "last", samples.last().value },
                { "last_time_s", samples.last().time } };
            const int count = qMin(limit, n);
            if (count) {
                QJsonArray points;
                for (int i = 0; i < count; ++i) {
                    const auto s = samples.at(count == 1 ? n - 1 : i * (n - 1) / (count - 1));
                    points.append(QJsonArray { s.time, s.value });
                }
                stats.insert("samples", points);
            }
            data.insert(ch.name, stats);
        }
    }
    if (data.isEmpty())
        return failure("No plotted samples in interval");
    const bool current = m_sampleSession == m_device.generation() && m_device.available();
    const auto age = m_sampleAge.isValid() ? m_sampleAge.elapsed() : -1;
    const bool live = current && m_device.waveform().running() && age >= 0 && age < 500 && end >= last;
    return { { "start", start }, { "end", end }, { "series", data },
        { "streaming", m_device.waveform().running() },
        { "data_source",
            !current                     ? "previous_session"
                : start < m_sessionStart ? "mixed_history"
                : live                   ? "live_buffer"
                                         : "history" },
        { "last_sample_age_ms", double(age) }, { "session_start_s", m_sessionStart },
        { "dropped_samples", double(m_device.waveform().droppedSamples()) } };
}

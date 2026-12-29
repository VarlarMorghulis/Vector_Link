#include "mainwindow.h"
#include "aipolicy.h"
#include "modefields.h"
#include <QSlider>
#include <QScopedValueRollback>
#include <QApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <cmath>
#include <QUuid>

namespace
{
const QStringList pages = { "firmware", "parameters", "debug", "analysis", "settings" };
const QStringList axes = { "current", "speed", "position" };
const QStringList debugModes = axes + QStringList { "motor_identification", "encoder_calibration", "anticogging_calibration" };

QJsonObject error(const QString &why) { return { { "error", why } }; }

QStringList strings(QJsonValue v)
{
    QStringList out;
    for (auto key : v.toArray())
        if (!out.contains(key.toString()))
            out << key.toString();
    return out;
}

bool waitUntil(const std::function<bool()> &done, int ms,
    QEventLoop::ProcessEventsFlags flags = QEventLoop::ExcludeUserInputEvents)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < ms) {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec(flags);
    }
    return done();
}
}

QJsonObject MainWindow::controlTool(const QString &name, const QJsonObject &a)
{
    auto &wave = m_device.waveform();
    auto state = [&] {
        auto *debug = m_leftPanel->findChild<QStackedWidget *>("debugModePages");
        auto *parameters = m_parameterPanel->findChild<QStackedWidget *>("parameterEditor");
        QString tab;
        if (m_currentModeIndex == 2 && debug)
            tab = debugModes.value(debug->currentIndex());
        if (m_currentModeIndex == 3 && m_analysisPages)
            tab = axes.value(m_analysisPages->currentIndex());
        if (m_currentModeIndex == 1 && parameters) {
            auto buttons = m_parameterPanel->findChildren<QPushButton *>("parameterMenuItem");
            if (auto *b = buttons.value(parameters->currentIndex()))
                tab = b->text().trimmed().toLower();
        }
        QJsonArray selected, visible;
        for (auto id : m_selection.ids)
            selected.append(waveNameForChannelId(id));
        for (const auto &axis : std::as_const(m_axes))
            for (const auto &key : axis.plot->enabledChannels())
                visible.append(key);
        return QJsonObject { { "page", pages.value(m_currentModeIndex) }, { "tab", tab },
            { "demo", m_demo }, { "version", VECTOR_LINK_VERSION }, { "permission_level", AiPolicy::permissionLevel() },
            { "ai_panel", m_aiExpanded && m_aiDock->isVisible() }, { "streaming", wave.running() },
            { "pending", wave.startPending() }, { "sources", selected }, { "visible", visible },
            { "span_s", m_waveTimeSpan }, { "auto_scale", m_waveAutoScale } };
    };
    if (name == "vl_get_ui_state")
        return state();
    if (name == "vl_stop_run") {
        if (!m_device.available() || m_device.exchangeActive() || m_serialCloseInProgress)
            return error("设备未连接或正在通信");
        if (m_sweepRunning) {
            stopSweep();
            return { { "stop_requested", true } };
        }
        if (a.value("target") == "sweep")
            return error("当前没有扫频任务");
        float confirmed = -1;
        if (!m_device.writeModeCommand(0, &confirmed) || confirmed != 0 || m_device.mode() != 0)
            return error("停机指令未确认，请立即检查设备状态");
        return { { "stopped", true } };
    }
    if (m_firmwareUploadActive || m_sweepRunning || m_device.exchangeActive() || m_serialCloseInProgress
        || QApplication::activeModalWidget() || QApplication::activePopupWidget())
        return error("GUI busy");
    if (auto *input = qobject_cast<QLineEdit *>(QApplication::focusWidget()); input && !input->isReadOnly())
        return error("Finish manual editing first");
    if (name == "vl_set_current_ref") {
        if (!a.value("amps").isDouble())
            return error("缺少电流给定值");
        return requestModeValue("current", "Current Ref", a.value("amps").toDouble());
    }
    if (name == "vl_set_mode_parameter") {
        if (!a.value("value").isDouble())
            return error("需要数值");
        return requestModeValue(
            a.value("mode").toString(), a.value("field").toString().trimmed(), a.value("value").toDouble());
    }
    if (name == "vl_request_run")
        return requestRun(a.value("mode").toString());
    if (name == "vl_navigate" || name == "vl_set_debug_tab") {
        int page = name == "vl_set_debug_tab" ? 2 : pages.indexOf(a.value("page").toString());
        QString tab = a.value("tab").toString().toLower();
        if (page < 0)
            return error("Unknown page");
        QPushButton *target = nullptr;
        if (!tab.isEmpty()) {
            if (page == 2) {
                ensureDebugPanelsCreated();
                for (auto *b : m_leftPanel->findChildren<QPushButton *>())
                    if (b->property("debugTab").isValid() && debugModes.contains(tab)
                        && b->property("debugTab").toInt() == debugModes.indexOf(tab))
                        target = b;
            } else if (page == 3) {
                ensureAnalysisPanelCreated();
                target = m_analysisTabs.value(axes.indexOf(tab));
            } else if (page == 1) {
                ensureParameterPanelCreated();
                for (auto *b : m_parameterPanel->findChildren<QPushButton *>("parameterMenuItem"))
                    if (b->text().trimmed().toLower() == tab)
                        target = b;
            }
            if (!target || !target->isEnabled())
                return error("Unknown or disabled tab");
        }
        selectNavigationMode(page);
        if (target)
            target->click();
        return state();
    }
    if (name == "vl_set_ai_panel") {
        m_aiExpanded = a.value("open").toBool();
        if (m_aiExpanded && (m_currentModeIndex == 0 || m_currentModeIndex == 4))
            selectNavigationMode(2);
        updateAiDock();
        return state();
    }
    if (name == "vl_focus_parameter") {
        const auto id = a.value("id").toInt(-1);
        if (GainProposal::descriptor(id)) {
            locateGain(id);
            return state();
        }
        ensureDebugPanelsCreated();
        ensureAnalysisPanelCreated();
        for (int page : { 1, 2, 3 }) {
            auto *root = page == 1 ? m_parameterPanel : page == 2 ? m_leftPanel : m_analysisPanel;
            auto *stack = root->findChild<QStackedWidget *>(page == 1 ? "parameterEditor" : "debugModePages");
            if (!stack)
                continue;
            for (auto *input : root->findChildren<QWidget *>()) {
                const auto prop = input->property("gainParamId");
                if (!prop.isValid() || prop.toInt() != id)
                    continue;
                for (int i = 0; i < stack->count(); ++i) {
                    if (!stack->widget(i)->isAncestorOf(input))
                        continue;
                    selectNavigationMode(page);
                    if (page == 1) {
                        if (auto *b = root->findChildren<QPushButton *>("parameterMenuItem").value(i))
                            b->click();
                    } else if (page == 2) {
                        for (auto *b : root->findChildren<QPushButton *>())
                            if (b->property("debugTab").isValid() && b->property("debugTab").toInt() == i)
                                b->click();
                    } else
                        m_analysisTabs.at(i)->click();
                    for (auto *area : root->findChildren<QScrollArea *>())
                        if (area->isAncestorOf(input))
                            area->ensureWidgetVisible(input);
                    m_workScroll->ensureWidgetVisible(input);
                    return state();
                }
            }
        }
        return error("No editor for this ID");
    }
    ensureDebugPanelsCreated();
    if (name == "vl_manage_math_channel" || name == "vl_set_channel_style")
        return editChannelTool(name, a);
    if (name == "vl_set_viewport") {
        double span = a.value("span_s").toDouble(m_waveTimeSpan);
        double start = a.value("start").toDouble(0), end = a.value("end").toDouble(wave.lastTime());
        bool range = a.contains("start") || a.contains("end");
        if (span < 0.001 || span > 60
            || (range
                && (wave.running() || a.contains("span_s") || start < qMax(0., wave.lastTime() - 60)
                    || end <= start || end > wave.lastTime())))
            return error("Invalid time range");
        if (a.contains("auto_scale"))
            m_waveAutoScaleButton->setChecked(a.value("auto_scale").toBool());
        if (range || a.contains("span_s")) {
            m_waveTimeSpan = range ? end - start : span;
            for (auto &axis : m_axes) {
                if (range)
                    axis.plot->setTimeRange(start, end, false);
                else
                    axis.plot->followLatest(span, false);
                axis.plot->queueReplot();
            }
        }
        return state();
    }
    if (name == "vl_stop_stream") {
        wave.publishPending();
        stopWaveStreaming(true);
        return state();
    }
    const auto keys = strings(a.value("channels"));
    if (name == "vl_get_telemetry")
        return telemetry(keys, a.value("duration_ms").toInt(500));
    if (name != "vl_start_stream" && name != "vl_configure_channels")
        return error("Unknown tool");
    const bool start = name == "vl_start_stream";
    if (start && !m_device.available())
        return error("Connect device first");
    if (wave.startPending())
        return error("Stream configuration pending");
    auto vars = mathVariables();
    const auto available = availableSources();
    const auto op = a.value("action").toString("add");
    for (const auto &key : keys)
        if (!vars.contains(key) || (op != "remove" && !available.contains(vars.value(key))))
            return error("Unknown or unavailable physical channel: " + key);
    QStringList next = op == "replace" ? QStringList {} : m_waveSelectionOrder;
    for (const auto &key : keys) {
        if (op == "remove")
            next.removeAll(key);
        else if (!next.contains(key))
            next << key;
    }
    WaveSelection plan;
    for (const auto &key : next)
        plan.addSource(vars.value(key));
    for (const auto &m : std::as_const(m_math))
        plan.addFormula(m, available, 255);
    if (plan.ids.size() > 8 || (start && plan.ids.isEmpty()))
        return error("Need 1 to 8 physical sources");
    const auto old = m_selection.ids;
    if (!keys.isEmpty()) {
        m_waveSelectionOrder = next;
        for (const auto &axis : std::as_const(m_axes))
            for (auto *action : axis.actions) {
                QSignalBlocker guard(action);
                action->setChecked(next.contains(action->data().toString()));
            }
        QSignalBlocker guard(m_waveChannelLimitSpin);
        m_waveChannelLimitSpin->setValue(qMax(int(plan.ids.size()), m_waveChannelLimitSpin->value()));
        updateChannelAvailability();
    }
    if (start)
        selectNavigationMode(2);
    if (start && !wave.running())
        startWaveStreaming();
    else if (old != m_selection.ids && wave.running())
        reconfigureWaveStreaming();
    if (wave.startPending() && !waitUntil([&] { return !wave.startPending(); }, 1400)) {
        stopWaveStreaming(true);
        return error("Stream configuration timed out");
    }
    if ((start && !wave.running()) || (wave.running() && wave.channelIds() != m_selection.ids))
        return error("Device did not confirm requested channels");
    return state();
}

QJsonObject MainWindow::telemetry(const QStringList &keys, int duration)
{
    auto &wave = m_device.waveform();
    if (!m_device.available() || wave.startPending() || keys.isEmpty())
        return error("No ready device");
    const auto vars = mathVariables();
    const auto original = wave.channelIds();
    const bool running = wave.running();
    auto ids = running ? original : QVector<quint16> {};
    const auto available = availableSources();
    for (const auto &key : keys) {
        if (key == "temperature")
            continue;
        const auto id = vars.value(key);
        if (!id || !available.contains(id))
            return error("Unknown or unavailable: " + key);
        if (!ids.contains(id))
            ids.append(id);
    }
    // Temperature is carried independently in every sample. A stopped
    // stream needs at least one physical channel for a temporary capture.
    if (ids.isEmpty())
        ids.append(vars.value("vbus"));
    if (ids.size() > 8)
        return error("All 8 channels are occupied; select fewer channels first");
    const auto generation = m_device.generation();
    const auto valid = [&] { return m_device.available() && m_device.generation() == generation; };
    const auto ready = [&] { return !valid() || !wave.startPending(); };
    wave.publishPending();
    if (!running)
        wave.start(ids);
    else if (ids != original)
        wave.reconfigure(ids);
    waitUntil(ready, 1400);
    QJsonObject data;
    const auto lost = wave.droppedSamples();
    if (valid() && wave.running() && !wave.startPending() && wave.channelIds() == ids) {
        struct Stats {
            int n = 0;
            double sum = 0, lo = 0, hi = 0, sq = 0, last = 0;
        };

        QVector<Stats> stats(ids.size() + 1);
        auto conn = connect(&wave, &WaveformStream::batchReady, this,
            [&](const QVector<WaveformStream::Sample> &samples, const QVector<quint16> &routes) {
                if (routes != ids)
                    return;
                for (const auto &s : samples)
                    for (int i = 0; i <= ids.size(); ++i) {
                        if (i < ids.size() && !(s.validMask & (1 << i)))
                            continue;
                        const double v = i == ids.size() ? s.temperatureC : s.values.at(i);
                        if (!std::isfinite(v))
                            continue;
                        auto &t = stats[i];
                        if (!t.n)
                            t.lo = t.hi = v;
                        ++t.n;
                        t.sum += v;
                        t.sq += v * v;
                        t.last = v;
                        t.lo = qMin(t.lo, v);
                        t.hi = qMax(t.hi, v);
                    }
            });
        // Let the operator interrupt a long measurement. Never restart a
        // stream that the user stopped or reconfigured during this interval.
        const auto changed = [&] {
            return !valid() || !wave.running() || wave.startPending() || wave.channelIds() != ids
                || m_sweepRunning;
        };
        waitUntil([&] { return changed() || !m_aiEnabled; }, duration,
            m_runGuard ? QEventLoop::ExcludeUserInputEvents : QEventLoop::AllEvents);
        wave.publishPending();
        disconnect(conn);
        if (changed())
            return error("Acquisition interrupted; operator controls take precedence");
        for (const auto &key : keys) {
            const auto id = vars.value(key);
            const auto t = stats.at(key == "temperature" ? ids.size() : ids.indexOf(id));
            if (!t.n)
                continue;
            QString unit;
            if (key == "temperature")
                unit = QStringLiteral("°C");
            else
                for (int i = 0; i < m_axes.size(); ++i)
                    for (const auto &ch : m_axes.at(i).channels)
                        if (ch.channelId == id)
                            unit = waveUnit(i, ch);
            data.insert(key,
                QJsonObject { { "n", t.n }, { "unit", unit }, { "mean", t.sum / t.n }, { "last", t.last },
                    { "min", t.lo }, { "max", t.hi }, { "peak_to_peak", t.hi - t.lo },
                    { "rms", std::sqrt(t.sq / t.n) } });
        }
    }
    if (!valid())
        return error("Device disconnected");
    if (!running)
        stopWaveStreaming(true);
    else if (ids != original) {
        if (wave.running())
            wave.reconfigure(original);
        else
            wave.start(original);
        if (!waitUntil(ready, 1400) || !wave.running() || wave.channelIds() != original)
            return error("Could not restore previous stream");
    }
    if (data.size() != keys.size())
        return error("No valid fresh samples for one or more channels");
    return { { "data_source", "fresh" }, { "series", data }, { "streaming", wave.running() },
        { "dropped_samples", int(wave.droppedSamples() - lost) } };
}

QJsonObject MainWindow::editChannelTool(const QString &name, const QJsonObject &a)
{
    const auto key = a.value("key").toString();
    const bool style = name == "vl_set_channel_style";
    const auto op = style ? QString("edit") : a.value("action").toString();
    const auto label = a.value("name").toString().trimmed();
    const auto color = a.value("color").toString();
    if (a.contains("color") && !QRegularExpression("^#[a-fA-F0-9]{6}$").match(color).hasMatch())
        return error("Use #RRGGBB");
    if (label.size() > 32 || a.value("unit").toString().size() > 12)
        return error("Name or unit too long");
    if (!label.isEmpty())
        for (const auto &axis : std::as_const(m_axes))
            for (const auto &ch : axis.channels)
                if (ch.name != key
                    && (ch.label.compare(label, Qt::CaseInsensitive) == 0
                        || ch.name.compare(label, Qt::CaseInsensitive) == 0))
                    return error("Duplicate channel name");
    if (style) {
        if (label.isEmpty() && color.isEmpty())
            return error("Supply name or color");
        for (int i = 0; i < m_axes.size(); ++i)
            for (int j = 0; j < m_axes.at(i).channels.size(); ++j) {
                auto ch = m_axes.at(i).channels.at(j);
                if (ch.channelId && ch.name == key) {
                    applyFixedStyle(
                        i, j, label.isEmpty() ? ch.label : label, color.isEmpty() ? ch.color : QColor(color));
                    return { { "updated", key } };
                }
            }
    }
    MathChannel item;
    if (op == "create") {
        if (!key.isEmpty() || label.isEmpty() || !a.contains("axis"))
            return error("Create requires name, axis and expression");
        item.key = "math/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        item.axis = axes.indexOf(a.value("axis").toString());
    } else {
        for (const auto &m : std::as_const(m_math))
            if (m.key == key)
                item = m;
        if (item.key.isEmpty())
            return error("Unknown math key");
        if (op == "delete") {
            replaceMathChannel(key, nullptr);
            return { { "deleted", key }, { "name", item.name } };
        }
        if (a.contains("axis") && axes.value(item.axis) != a.value("axis").toString())
            return error("Axis cannot be moved");
    }
    if (op == "edit" || op == "create") {
        if (!label.isEmpty())
            item.name = label;
        if (!color.isEmpty())
            item.color = color;
        item.expression = a.value("expression").toString(item.expression);
        item.unit = a.value("unit").toString(item.unit);
        item.right = a.value("right").toBool(item.right);
        QString why;
        if (!item.program.compile(item.expression, mathVariables(), &why))
            return error(why);
    } else
        item.enabled = op == "show";
    auto plan = waveSelection(0);
    auto available = availableSources();
    for (const auto &m : std::as_const(m_math))
        if (m.key != key)
            plan.addFormula(m, available, 255);
    plan.addFormula(item, available, 255);
    if (plan.ids.size() > 8)
        return error("More than 8 hardware channels");
    if (op == "show" || op == "hide") {
        for (auto &m : m_math)
            if (m.key == key)
                m.enabled = item.enabled;
        saveMathChannels();
        updateChannelAvailability();
        reconfigureWaveStreaming();
    } else
        replaceMathChannel(key, &item);
    return { { "key", item.key }, { "name", item.name }, { "visible", m_selection.active.contains(item.key) } };
}

QJsonObject MainWindow::requestModeValue(const QString &modeName, const QString &field, double value)
{
    using namespace VectorLinkParameters;
    const int page = ModeFields::modes().indexOf(modeName);
    const auto *d = ModeFields::find(page, field);
    if (!d)
        return error("该模式不支持此字段，请查询 vl_get_mode_fields");
    const quint16 id = d->id;
    const QString label = QString::fromUtf8(d->name);
    const QString unit = QString::fromUtf8(d->unit) == "/" ? QString() : " " + QString::fromUtf8(d->unit);
    const float target = float(value);
    auto format = [&](double x) { return QString::number(x, 'f', d->decimals); };
    if (!std::isfinite(value) || !std::isfinite(target) || !std::isfinite(target * 6.283186f)
        || format(value).toDouble() != value || format(target) != format(value))
        return error(QString("%1 要求可表示的数值，最多 %2 位小数").arg(label).arg(d->decimals));
    if ((d->hasRange && (value < d->minimum || value > d->maximum))
        || (ModeFields::binary(id) && value != 0 && value != 1) || (id == 0x130 && std::abs(value) > 1))
        return error(label + " 超出允许范围");
    const auto session = m_device.generation();
    const auto epoch = m_device.statusEpoch();
    const auto reset = m_runtimeSetpointResetEpoch;
    const int mode = m_device.mode();
    const int sweepBase = debugModes.size();
    const bool sweep = page >= sweepBase;
    if (!m_device.available())
        return error("请先连接设备");
    if (mode != 0 && mode != ModeFields::runningMode(id))
        return error("运行时仅允许修改当前模式对应的给定值，其他配置请先停机");
    ensureDebugPanelsCreated();
    if (sweep)
        ensureAnalysisPanelCreated();
    auto *slider = m_leftPanel->findChild<QSlider *>("debugSetpointSlider");
    auto *flush = m_leftPanel->findChild<QTimer *>("debugSetpointFlushTimer");
    auto ready = [&] {
        return m_aiEnabled && AiPolicy::permissionLevel() == AiPolicy::Run && m_device.available()
            && m_serialConnectionEstablished && !m_serialCloseInProgress && !m_firmwareUploadActive
            && !m_sweepRunning && !m_device.exchangeActive() && m_paramUploadAllButton->isEnabled()
            && m_device.generation() == session && m_device.statusEpoch() == epoch
            && m_runtimeSetpointResetEpoch == reset && m_device.mode() == mode && !m_device.error()
            && !(slider && slider->isSliderDown()) && !(flush && flush->isActive());
    };
    if (!ready())
        return error("设备故障或正忙，未写入");
    const QString key = ModeFields::syncKey(*d);
    auto read = [&](int param, float &v) {
        return ready() && m_device.readParameterValue(param, &v) && std::isfinite(v) && ready();
    };

    struct Snapshot {
        float before = 0;
        double limit = 0;
    };

    auto check = [&](Snapshot &s) -> QString {
        float currentMode = -1, fault = -1;
        if (!read(id, s.before))
            return "无法读取原值，未写入";
        if (d->outputLimitId) {
            const bool current = id == MotorControlIsRef;
            float limit = 0, hard = 0;
            double ui = 0;
            if (!read(d->outputLimitId, limit)
                || !read(current ? MotorLimitMaxPhaseCurrent : MotorLimitMaxSpeed, hard)
                || !readParameterUiValueByKey(current ? "current output limit" : "speed output limit", &ui)
                || limit < 0 || hard <= 0 || ui < 0 || !std::isfinite(ui))
                return "无法确认给定限值";
            s.limit = qMin(ui, double(qMin(limit, hard)));
            if (std::abs(target) > float(s.limit))
                return QString("当前允许 ±%1%2，未写入").arg(s.limit).arg(unit);
        } else if (id >= 0x124 && id <= 0x127) {
            s.limit = GainProposal::readCeiling(m_device, id);
            if (!ready() || value < 0 || value > s.limit)
                return "电机模型无效或电流环增益超限";
        } else if (id == 0x146 || id == 0x147 || id == MotorControlCalibCurrent) {
            float max = 0;
            if (!read(id == MotorControlCalibCurrent ? MotorLimitMaxPhaseCurrent : MotorLimitMaxSpeed, max)
                || max <= 0 || std::abs(target) > max || (id == 0x147 && value < 0))
                return "超过设备允许范围";
            s.limit = max;
        } else if (id == MotorControlIsUseSensorless && target == 1) {
            float mtpa = 0;
            float anticog = 0;
            double uiMtpa = 0;
            double uiAnticog = 0;
            if (!read(MotorControlIsUseMtpaFw, mtpa) || mtpa != 0
                || !readParameterUiValueByKey("MTPA/Field Weakening enable", &uiMtpa) || uiMtpa != 0)
                return "请先确认 MTPA/弱磁已关闭";
            if (!read(MotorControlIsUseAnticogging, anticog) || anticog != 0
                || !readParameterUiValueByKey("Anticogging enable", &uiAnticog) || uiAnticog != 0)
                return "请先确认抗齿槽转矩补偿已关闭";
        }
        if (id == 0x148 || id == 0x149 || id == 0x14d || id == 0x14e) {
            const bool first = id == 0x148 || id == 0x14d;
            const int other = first ? id + 1 : id - 1;
            double ui = 0;
            if (!readParameterUiValueByKey(QString("analysis/%1").arg(other), &ui)
                || (first ? value >= ui : value <= ui))
                return "起始频率必须小于终止频率";
        }
        if (!read(Mode, currentMode) || currentMode != mode || !read(Error, fault) || fault != 0)
            return "设备状态未确认或发生变化，未写入";
        return {};
    };
    Snapshot before;
    if (auto why = check(before); !why.isEmpty())
        return error(why);
    const auto nav = controlTool("vl_navigate",
        { { "page", sweep ? "analysis" : "debug" },
            { "tab", sweep ? (page == sweepBase + 2 ? "speed" : "current") : modeName } });
    if (nav.contains("error") || !ready())
        return error("设备或页面状态变化，未写入");
    if (page == sweepBase || page == sweepBase + 1)
        syncParameterUiValueByKey("analysis/axis_select", page == sweepBase ? 1 : 0);
    Snapshot now;
    if (auto why = check(now); !why.isEmpty())
        return error(why);
    if (now.before != before.before || now.limit != before.limit || !ready())
        return error("设备、原值或限值已变化，未写入");
    float confirmed = 0, actual = 0;
    if (!m_device.sendParameterWriteConfirmed(id, target, &confirmed) || !read(id, actual))
        return error("写入或回读未确认，请检查设备值，不自动重试");
    syncParameterUiValueByKey(key, actual);
    if (id == MotorControlCurrentBandwidth) {
        for (int i = 0x124; i <= 0x127; ++i) {
            float gain;
            if (!read(i, gain))
                return error("带宽已写入，请重新读取电流环增益");
            syncParameterUiValueByKey(QString::fromUtf8(GainProposal::descriptor(i)->name).toLower(), gain);
        }
    }
    if (id == MotorControlCurrentOutputLimit || id == MotorControlSpeedOutputLimit) {
        const bool current = id == MotorControlCurrentOutputLimit;
        float ref;
        if (!read(current ? MotorControlIsRef : MotorControlSpeedRef, ref))
            return error("限值已写入，请重新读取对应给定");
        syncParameterUiValueByKey(current ? "current ref" : "speed ref", ref);
    }
    if (format(confirmed) != format(value) || format(actual) != format(value))
        return error("给定未匹配，设备实际回读 " + format(actual) + unit);
    return { { "mode", modeName }, { "field", label }, { "value", actual }, { "unit", unit.trimmed() },
        { "verified", true } };
}

QJsonObject MainWindow::requestRun(const QString &mode)
{
    const QStringList modes = debugModes + QStringList { "sweep_id", "sweep_iq", "sweep_speed" };
    const int index = modes.indexOf(mode);
    if (index < 0 || AiPolicy::permissionLevel() != AiPolicy::Run)
        return error("无效模式或未授权 L2");
    const int sweepBase = debugModes.size();
    const bool sweep = index >= sweepBase;
    const int page = sweep ? 3 : 2;
    const int tab = sweep ? int(index == sweepBase + 2) : index;
    const quint64 session = m_device.generation();
    auto available = [&] {
        return m_aiEnabled && AiPolicy::permissionLevel() == AiPolicy::Run && session == m_device.generation()
            && m_device.available() && m_serialConnectionEstablished && !m_serialCloseInProgress
            && !m_firmwareUploadActive && !m_device.exchangeActive() && !m_sweepRunning && !m_debugRunLocked
            && m_device.mode() == 0 && m_device.error() == 0;
    };
    if (!available())
        return error("启动前请连接设备，确认停机且无故障");
    auto selection
        = controlTool("vl_navigate", { { "page", pages[page] }, { "tab", sweep ? axes[tab] : mode } });
    if (selection.contains("error"))
        return selection;
    if (sweep && tab == 0)
        syncParameterUiValueByKey("analysis/axis_select", index == sweepBase ? 1. : 0.);
    auto *stack = sweep ? m_analysisPages : m_leftPanel->findChild<QStackedWidget *>("debugModePages");
    const auto entryEpoch = m_device.statusEpoch();
    auto safe = [&] {
        return available() && m_currentModeIndex == page && stack && stack->currentIndex() == tab
            && (!sweep || tab == 1 || m_analysisCurrentAxisId == (index == sweepBase))
            && entryEpoch == m_device.statusEpoch();
    };
    if (!safe())
        return error("状态发生变化，启动已取消");
    bool hasParameters = false;
    if (sweep) {
        for (const auto &binding : std::as_const(m_analysisParams)) {
            if (binding.page != tab || !binding.input || binding.input->isReadOnly())
                continue;
            bool ok = false;
            const auto value = binding.input->text().toDouble(&ok);
            if (!ok || !std::isfinite(value) || !binding.input->hasAcceptableInput())
                return error("请检查扫频参数");
            for (const auto &d : VectorLinkParameters::all())
                if (d.id == binding.paramId)
                    hasParameters = true;
        }
    } else {
        for (auto *input : stack->currentWidget()->findChildren<QLineEdit *>("debugParamInput")) {
            if (input->isReadOnly() || !input->isVisibleTo(stack->currentWidget()))
                continue;
            bool ok = false;
            const double value = input->text().toDouble(&ok);
            if (!ok || !std::isfinite(value) || !input->hasAcceptableInput())
                return error("请检查调试参数");
            for (const auto &d : VectorLinkParameters::all())
                if (d.id == input->property("gainParamId").toInt())
                    hasParameters = true;
        }
    }
    if (!hasParameters)
        return error("无法读取所选模式参数");
    // Measure actual DC bus voltage before any parameter or mode writes.
    QScopedValueRollback<std::function<bool()>> guard(m_runGuard, safe);
    const auto reading = telemetry({ "vbus" }, 200);
    const auto bus = reading.value("series").toObject().value("vbus").toObject();
    float minV = 0, maxV = 0;
    using namespace VectorLinkParameters;
    if (!safe() || bus.isEmpty() || !m_device.readParameterValue(MotorLimitMinVbus, &minV)
        || !m_device.readParameterValue(MotorLimitMaxVbus, &maxV)
        || !(minV > 0 && maxV > minV && bus.value("min").toDouble() > minV
            && bus.value("max").toDouble() < maxV))
        return error("无法确认母线电压处于设备允许范围，未启动。请检查供电、采集通道及设备状态。");
    if (!safe() || !m_device.confirmIdle() || !safe())
        return error("未能确认设备处于停机且无故障状态");
    if (sweep) {
        startSweep(true);
        if (!waitUntil([&] {
                return !m_sweepRunning || m_sweepPointCount > 0 || session != m_device.generation();
            }, 1000, QEventLoop::AllEvents)) {
            stopSweep();
            return error("设备未确认扫频启动，已请求停止。请检查设备状态。");
        }
        if (!m_sweepStartError.isEmpty())
            return error(m_sweepStartError);
    } else {
        m_debugRunButton->click();
    }
    const bool accepted = session == m_device.generation() && m_device.available() && !m_device.error()
        && (sweep ? m_sweepRunning : m_device.mode() == index + 1);
    if (!accepted)
        return error("启动未确认，请检查实际状态，不自动重试");
    return { { "mode", mode }, { "start_requested", true }, { "device_mode", m_device.mode() } };
}

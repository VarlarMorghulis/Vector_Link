#include "mainwindow.h"
#include "styledmessagedialog.h"
#include "testport.h"

#include <QApplication>
#include <QDoubleValidator>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QtGlobal>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "FAILED: %s\n", message);
        std::exit(1);
    }
}

bool closeVal(double a, double b)
{
    return std::abs(a - b) < 1e-4;
}

void sendMouse(QWidget *target, QEvent::Type type, const QPoint &localPos)
{
    const Qt::MouseButton button = (type == QEvent::MouseMove) ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = (type == QEvent::MouseButtonRelease) ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type,
                      QPointF(localPos),
                      QPointF(target->mapToGlobal(localPos)),
                      button,
                      buttons,
                      Qt::NoModifier);
    QApplication::sendEvent(target, &event);
}
} // namespace

class SetpointSafetyTest
{
    static void startWarnings()
    {
        TestPort port;
        MainWindow w(nullptr, &port);
        w.preloadDeferredPages();
        w.setMode(2);
        w.updateSerialState(true);
        w.syncParameterUiValueByKey("External encoder enable", 1);
        w.syncParameterUiValueByKey("Sensorless enable", 0);
        int starts = 0, stops = 0, readsAfterStop = 0;
        int rejectId = 0, startStatus = 8, stopStatus = 0;
        int eventFault = 0, pollFault = 0, delayedFault = 0;
        port.respond = [&](const QByteArray &frame) {
            const auto seq = quint8(frame[4]);
            const auto id = quint8(frame[8]) | (quint16(quint8(frame[9])) << 8);
            if (quint8(frame[6]) == OpParamReadOne) {
                if (id == 0x4c && stops) ++readsAfterStop;
                const int fault = stops ? delayedFault : pollFault;
                port.receive(param(OpParamReadOneResp, seq, id, id == 0x4c ? fault : 0));
            } else if (quint8(frame[6]) == OpParamWriteOne) {
                if (id != 0) {
                    port.receive(reply(FrameTypeParam, OpParamWriteOneResp, seq, frame.mid(8, 6),
                                       id == rejectId ? 6 : 0));
                } else if (frame == buildWriteParamFrame(0, 0, seq, true)) {
                    ++stops;
                    port.receive(param(OpParamWriteOneResp, seq, 0, 0, stopStatus));
                } else {
                    ++starts;
                    if (eventFault)
                        port.receive(buildFrame(FrameTypeEvent, OpStatusEvent,
                                               QByteArray(1, '\0') + char(eventFault), false, 0));
                    if (startStatus >= 0)
                        port.receive(param(OpParamWriteOneResp, seq, 0, 0, startStatus));
                }
            }
        };
        auto attempt = [&] {
            starts = stops = readsAfterStop = 0;
            w.m_device.applyDeviceStatus(0, 0);
            QString text;
            QTimer dismiss;
            QObject::connect(&dismiss, &QTimer::timeout, &w, [&] {
                if (auto *modal = QApplication::activeModalWidget()) {
                    for (auto *label : modal->findChildren<QLabel *>()) {
                        text += label->text();
                        if (label->wordWrap())
                            require(label->height() >= label->heightForWidth(label->width()), "clipped warning");
                    }
                    modal->close();
                }
            });
            dismiss.start(10);
            w.m_debugRunButton->click();
            require(!text.isEmpty(), "failed start must display a warning");
            return text;
        };
        pollFault = 2;
        require(attempt().contains("编码器错误") && !starts && !stops, "fresh preflight fault");
        pollFault = 0;
        rejectId = 0x010a;
        auto text = attempt();
        require(text.contains("外接编码器") && text.contains("超出") && !starts, "flag rejection");
        rejectId = 0x0128;
        text = attempt();
        require(text.contains("Current Bandwidth") && text.contains("超出") && !starts, "mode parameter rejection");
        rejectId = 0;
        eventFault = 10;
        text = attempt();
        require(text.contains("欠压") && text.contains("已确认停机") && starts == 1 && stops == 1,
                "fault event overrides busy reply");
        eventFault = 0;
        delayedFault = 8;
        text = attempt();
        require(text.contains("过流") && !text.contains("设备忙") && readsAfterStop == 1, "late fault code");
        delayedFault = 0;
        startStatus = 7;
        text = attempt();
        require(text.contains("主编码器") && starts == 1 && stops == 1 && readsAfterStop == 1,
                "write denial and diagnostic order");
        startStatus = 8;
        stopStatus = 8;
        text = attempt();
        require(text.contains("设备忙") && text.contains("未确认停机") && !readsAfterStop,
                "stop failure must remain visible");
        stopStatus = 0;
        startStatus = -1;
        text = attempt();
        require(text.contains("未收到有效应答") && starts == 1 && stops == 1, "lost ACK, no retry");
    }

public:
    static void run()
    {
        qputenv("VECTOR_LINK_INITIAL_CHECK_DELAY_MS", "600000");

        MainWindow window;
        window.preloadDeferredPages();
        window.setMode(2); // Switch to Debug page so debug widgets are visible and laid out
        window.resize(1024, 760);
        window.show();
        QApplication::processEvents();

        auto readRef = [&window](const QString &key) -> double {
            double val = std::numeric_limits<double>::quiet_NaN();
            require(window.readParameterUiValueByKey(key, &val), "readParameterUiValueByKey failed");
            return val;
        };

        auto setRef = [&window](const QString &key, double value) {
            window.syncParameterUiValueByKey(key, value);
        };

        auto *slider = window.findChild<QSlider *>(QStringLiteral("debugSetpointSlider"));
        require(slider != nullptr, "debugSetpointSlider not found");

        const QList<QLineEdit *> rangeInputs =
            window.findChildren<QLineEdit *>(QStringLiteral("debugSliderRangeInput"));
        require(rangeInputs.size() >= 2, "debugSliderRangeInput pair not found");
        QLineEdit *minimumInput = rangeInputs.at(0);
        QLineEdit *maximumInput = rangeInputs.at(1);

        QPushButton *currentTab = nullptr;
        QPushButton *speedTab = nullptr;
        QPushButton *positionTab = nullptr;
        QPushButton *identificationTab = nullptr;
        for (auto *btn : window.findChildren<QPushButton *>(QStringLiteral("debugModeTab"))) {
            if (btn->text() == QStringLiteral("Current Mode")) {
                currentTab = btn;
            } else if (btn->text() == QStringLiteral("Speed Mode")) {
                speedTab = btn;
            } else if (btn->text() == QStringLiteral("Position Mode")) {
                positionTab = btn;
            } else if (btn->text() == QStringLiteral("Motor Identification")) {
                identificationTab = btn;
            }
        }
        require(currentTab && speedTab && positionTab && identificationTab, "Debug mode tabs not found");

        // Ref entry and slider endpoints follow the same two device settings.
        auto setRange = [&](double lo, double hi) {
            minimumInput->setText(QString::number(lo));
            maximumInput->setText(QString::number(hi));
            maximumInput->editingFinished();
        };
        auto checkRange = [&](double lo, double hi) {
            require(closeVal(minimumInput->text().toDouble(), lo), "Unexpected slider minimum");
            require(closeVal(maximumInput->text().toDouble(), hi), "Unexpected slider maximum");
        };
        checkRange(-3, 3);
        setRange(-8, 12);
        checkRange(-3, 3);
        setRange(-1.25, 2);
        checkRange(-1.25, 2);
        setRef(QStringLiteral("current ref"), -1.25);
        setRef(QStringLiteral("current output limit"), 0.75);
        checkRange(-0.75, 0.75);
        require(closeVal(readRef(QStringLiteral("current ref")), -0.75), "Current limit reduced");
        speedTab->click();
        checkRange(-10, 10);
        setRef(QStringLiteral("speed output limit"), 80);
        setRange(-20, 45);
        setRange(-91, 85);
        checkRange(-20, 45);
        setRef(QStringLiteral("speed ref"), 74);
        require(closeVal(readRef(QStringLiteral("speed ref")), 74), "Speed above old fixed range");
        setRef(QStringLiteral("speed output limit"), 0);
        checkRange(0, 0);
        require(!slider->isEnabled() && closeVal(readRef(QStringLiteral("speed ref")), 0),
                "Zero speed output limit must disable motion through the slider");
        setRef(QStringLiteral("speed output limit"), 10);
        require(slider->isEnabled(), "Restoring the limit must re-enable the slider");
        checkRange(-10, 10);
        setRef(QStringLiteral("current output limit"), 5);
        currentTab->click();
        checkRange(-0.75, 0.75);

        // The shared editors keep independent ranges, even without pressing Enter.
        setRange(-1.25, 2);
        speedTab->click();
        setRange(-4, 8);
        maximumInput->setFocus();
        maximumInput->selectAll();
        maximumInput->insert(QStringLiteral("7.25"));
        positionTab->click();
        checkRange(-50, 50);
        setRange(-12.5, 21);
        identificationTab->click();
        require(!slider->isVisible(), "Identification mode must hide the slider");
        speedTab->click();
        checkRange(-4, 7.25);
        speedTab->click();
        checkRange(-4, 7.25);
        setRange(8, 7.25);
        checkRange(-4, 7.25);
        minimumInput->setText(QStringLiteral("-"));
        currentTab->click();
        checkRange(-1.25, 2);
        require(closeVal(readRef(QStringLiteral("current ref")), -0.75),
                "Restoring a range must not change the setpoint");
        setRef(QStringLiteral("speed output limit"), 6);
        positionTab->click();
        checkRange(-12.5, 21);
        speedTab->click();
        checkRange(-4, 6);
        setRange(1, 4);
        positionTab->click();
        speedTab->click();
        checkRange(1, 4);
        positionTab->click();
        window.resetCurrentSpeedSetpoints(false);
        speedTab->click();
        checkRange(0, 4);
        setRef(QStringLiteral("speed output limit"), 10);
        identificationTab->click();
        window.restoreDefaultParameters();
        speedTab->click();
        checkRange(-10, 10);
        positionTab->click();
        checkRange(-50, 50);
        currentTab->click();
        checkRange(-3, 3);

        // Case 1: Current Mode fault resets Current Ref and Speed Ref, preserves Pos Ref
        setRef(QStringLiteral("current ref"), 2.50);
        setRef(QStringLiteral("speed ref"), 8.00);
        setRef(QStringLiteral("pos ref"), 12.345);
        window.m_device.applyDeviceStatus(1, 0);
        window.m_device.applyDeviceStatus(0, int(MainWindow::DebugFault::OverCurrent));
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 1: current ref should be 0");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 1: speed ref should be 0");
        require(closeVal(readRef(QStringLiteral("pos ref")), 12.345), "Case 1: pos ref should remain 12.345");
        require(slider->value() == 5000, "Case 1: Current Mode slider should return to 0 midpoint (5000)");

        // Case 2: Speed Mode fault resets Speed Ref and Current Ref
        speedTab->click();
        QApplication::processEvents();
        setRef(QStringLiteral("speed ref"), -12.50);
        setRef(QStringLiteral("current ref"), 1.20);
        window.m_device.applyDeviceStatus(2, 0);
        window.m_device.applyDeviceStatus(0, int(MainWindow::DebugFault::OverSpeed));
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 2: current ref should be 0");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 2: speed ref should be 0");
        require(slider->value() == 5000, "Case 2: Speed Mode slider should return to 0 midpoint (5000)");

        // Case 3: Instant fault when previousMode == 0 and unknown fault code 99
        currentTab->click();
        QApplication::processEvents();
        window.m_device.applyDeviceStatus(0, 0);
        setRef(QStringLiteral("current ref"), 3.00);
        setRef(QStringLiteral("speed ref"), 6.00);
        window.m_device.applyDeviceStatus(0, 99);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 3: current ref should be 0 on unknown fault");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 3: speed ref should be 0 on unknown fault");

        // Case 4: Fault cleared recovery resets any lingering refs
        setRef(QStringLiteral("current ref"), 1.00);
        setRef(QStringLiteral("speed ref"), 2.00);
        window.m_device.applyDeviceStatus(0, int(MainWindow::DebugFault::OverVoltage));
        setRef(QStringLiteral("current ref"), 1.00);
        setRef(QStringLiteral("speed ref"), 2.00);
        window.m_device.applyDeviceStatus(0, 0);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 4: current ref should be 0 on fault clear");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 4: speed ref should be 0 on fault clear");

        // Case 5: Normal idle (0, 0) -> (0, 0) polling must preserve user pre-run edits
        setRef(QStringLiteral("current ref"), 1.75);
        setRef(QStringLiteral("speed ref"), 4.25);
        window.m_device.applyDeviceStatus(0, 0);
        require(closeVal(readRef(QStringLiteral("current ref")), 1.75), "Case 5: idle poll must keep current ref");
        require(closeVal(readRef(QStringLiteral("speed ref")), 4.25), "Case 5: idle poll must keep speed ref");

        // Case 6: Unexpected USB disconnect while connected even when mode is already 0
        window.m_serialConnectionEstablished = true;
        setRef(QStringLiteral("current ref"), 2.00);
        setRef(QStringLiteral("speed ref"), 5.00);
        setRef(QStringLiteral("pos ref"), 7.50);
        window.closeSerialPort(false);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 6: disconnect should zero current ref");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 6: disconnect should zero speed ref");
        require(closeVal(readRef(QStringLiteral("pos ref")), 7.50), "Case 6: disconnect must preserve pos ref");

        // Case 7: Active slider drag aborted mid-drag by fault does not snap back
        currentTab->click();
        QApplication::processEvents();
        window.m_device.applyDeviceStatus(1, 0);
        const QPoint centerPos = slider->rect().center();
        const QPoint dragPos(int(slider->width() * 0.85), slider->height() / 2);
        sendMouse(slider, QEvent::MouseButtonPress, centerPos);
        require(slider->isSliderDown(), "Case 7: slider should be down after press on handle");
        sendMouse(slider, QEvent::MouseMove, dragPos);
        require(readRef(QStringLiteral("current ref")) > 0.5, "Case 7: dragging slider should raise current ref");

        // Inject fault mid-drag
        window.m_device.applyDeviceStatus(0, int(MainWindow::DebugFault::OverCurrent));
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 7: fault mid-drag must zero current ref");
        require(slider->value() == 5000, "Case 7: slider must jump back to 0 midpoint");

        // Continue moving mouse while still pressed and then release
        sendMouse(slider, QEvent::MouseMove, dragPos);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 7: post-fault mouse move must stay 0");
        require(slider->value() == 5000, "Case 7: post-fault mouse move must not snap slider back");
        sendMouse(slider, QEvent::MouseButtonRelease, dragPos);
        QApplication::processEvents();
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 7: release after aborted drag must stay 0");
        require(slider->value() == 5000, "Case 7: slider value after release must stay at 0 midpoint");
        require(!slider->isSliderDown(), "Case 7: slider must no longer be down after release");

        // Verify slider drag works normally again on a fresh press
        window.m_device.applyDeviceStatus(1, 0);
        sendMouse(slider, QEvent::MouseButtonPress, centerPos);
        sendMouse(slider, QEvent::MouseMove, dragPos);
        require(readRef(QStringLiteral("current ref")) > 0.5, "Case 7: fresh slider drag must work normally");
        sendMouse(slider, QEvent::MouseButtonRelease, dragPos);
        QApplication::processEvents();

        // Case 8: Slider custom range excluding 0 gets expanded to include 0 on disconnect
        minimumInput->setText(QStringLiteral("1.00"));
        maximumInput->setText(QStringLiteral("5.00"));
        setRef(QStringLiteral("current ref"), 2.50);
        window.m_serialConnectionEstablished = true;
        window.m_device.applyDeviceStatus(1, 0);
        window.closeSerialPort(false);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 8: current ref should be 0");
        require(closeVal(minimumInput->text().toDouble(), 0.0), "Case 8: minimumInput should clamp to 0.00");
        require(slider->value() == 0, "Case 8: slider should be at 0 on [0.00, 5.00] range");

        // Case 9: Reset epoch tracking (wire event precedence is tested in devicesession_test)
        const quint64 epochBefore = window.m_runtimeSetpointResetEpoch;
        window.resetCurrentSpeedSetpoints(false);
        require(window.m_runtimeSetpointResetEpoch == epochBefore + 1, "Case 9: reset epoch must increment");
        // Case 10: Debug slider trailing flush timer exists and is stopped on reset
        auto *flushTimer = window.findChild<QTimer *>(QStringLiteral("debugSetpointFlushTimer"));
        require(flushTimer != nullptr, "Case 10: debugSetpointFlushTimer not found");
        require(flushTimer->isSingleShot(), "Case 10: debugSetpointFlushTimer must be single-shot");
        flushTimer->start(25);
        require(flushTimer->isActive(), "Case 10: flush timer should be active before reset");
        window.resetCurrentSpeedSetpoints(false);
        require(!flushTimer->isActive(), "Case 10: resetCurrentSpeedSetpoints must stop flush timer");

        // Case 11: All Kp / Ki inputs accept and format 3 decimal places
        const QStringList kpKiKeys = {
            QStringLiteral("id kp"),
            QStringLiteral("id ki"),
            QStringLiteral("iq kp"),
            QStringLiteral("iq ki"),
            QStringLiteral("speed kp"),
            QStringLiteral("speed ki"),
            QStringLiteral("pos kp"),
        };
        for (const QString &key : kpKiKeys) {
            window.syncParameterUiValueByKey(key, 0.123);
            require(closeVal(readRef(key), 0.123), "Case 11: Kp/Ki must preserve 3 decimal places");
        }
        for (auto *row : window.findChildren<QWidget *>(QStringLiteral("debugParamRow"))) {
            auto *label = row->findChild<QLabel *>(QStringLiteral("debugParamLabel"));
            auto *input = row->findChild<QLineEdit *>(QStringLiteral("debugParamInput"));
            if (!label || !input) {
                continue;
            }
            if (label->text().endsWith(QStringLiteral("Kp")) || label->text().endsWith(QStringLiteral("Ki"))) {
                auto *validator = qobject_cast<const QDoubleValidator *>(input->validator());
                require(validator != nullptr && validator->decimals() == 3,
                        "Case 11: Kp/Ki QDoubleValidator must allow 3 decimal places");
                require(input->text() == QStringLiteral("0.123"),
                        "Case 11: Kp/Ki display text must format to 3 decimal places");
            }
        }

        // Case 12: Analysis Current Test Id/Iq select greys out and locks inactive axis inputs
        window.setMode(3); // Switch to Analysis page
        QApplication::processEvents();
        auto findAnalysisInput = [&window](quint16 paramId) -> QLineEdit * {
            for (const auto &binding : std::as_const(window.m_analysisParams)) {
                if (binding.page == 0 && binding.paramId == paramId) {
                    return binding.input;
                }
            }
            return nullptr;
        };
        QLineEdit *idDc = findAnalysisInput(0x0153);
        QLineEdit *idSin = findAnalysisInput(0x0154);
        QLineEdit *iqDc = findAnalysisInput(0x0144);
        QLineEdit *iqSin = findAnalysisInput(0x0145);
        require(idDc && idSin && iqDc && iqSin, "Case 12: Current Test Id/Iq inputs not found");

        // Default selection is Id -> Id inputs editable, Iq inputs greyed/disabled
        require(idDc->isEnabled() && !idDc->isReadOnly() && idDc->property("editable").toBool(),
                "Case 12: Id Ref dc must be editable when Id is selected");
        require(idSin->isEnabled() && !idSin->isReadOnly() && idSin->property("editable").toBool(),
                "Case 12: Id Ref sin must be editable when Id is selected");
        require(!iqDc->isEnabled() && iqDc->isReadOnly() && !iqDc->property("editable").toBool(),
                "Case 12: Iq Ref dc must be disabled/grey when Id is selected");
        require(!iqSin->isEnabled() && iqSin->isReadOnly() && !iqSin->property("editable").toBool(),
                "Case 12: Iq Ref sin must be disabled/grey when Id is selected");

        // Switch to Iq -> Iq inputs editable, Id inputs greyed/disabled
        window.syncParameterUiValueByKey(QStringLiteral("analysis/axis_select"), 0.0);
        require(!idDc->isEnabled() && idDc->isReadOnly() && !idDc->property("editable").toBool(),
                "Case 12: Id Ref dc must be disabled/grey when Iq is selected");
        require(!idSin->isEnabled() && idSin->isReadOnly() && !idSin->property("editable").toBool(),
                "Case 12: Id Ref sin must be disabled/grey when Iq is selected");
        require(iqDc->isEnabled() && !iqDc->isReadOnly() && iqDc->property("editable").toBool(),
                "Case 12: Iq Ref dc must be editable when Iq is selected");
        require(iqSin->isEnabled() && !iqSin->isReadOnly() && iqSin->property("editable").toBool(),
                "Case 12: Iq Ref sin must be editable when Iq is selected");

        // Switch back to Id
        window.syncParameterUiValueByKey(QStringLiteral("analysis/axis_select"), 1.0);
        require(idDc->isEnabled() && !iqDc->isEnabled(),
                "Case 12: switching back to Id must re-enable Id and disable Iq");

        // Case 13: Pre-sweep confirmation prompts match Current Test (Id/Iq) and Speed Test rules
        require(window.sweepStartConfirmPrompt(0).isEmpty(),
                "Case 13: Current Test with Id selected must not require confirmation prompt");
        window.syncParameterUiValueByKey(QStringLiteral("analysis/axis_select"), 0.0);
        require(window.sweepStartConfirmPrompt(0) == QStringLiteral("启用q轴扫频，请确保电机已锁轴"),
                "Case 13: Current Test with Iq selected must prompt to lock rotor");
        require(window.sweepStartConfirmPrompt(1) == QStringLiteral("电机将启动，请注意安全"),
                "Case 13: Speed Test must prompt motor start safety notice");

        // Verify StyledMessageDialog::confirm OK and Cancel return values
        QTimer::singleShot(10, [&]() {
            QWidget *modal = QApplication::activeModalWidget();
            require(modal != nullptr, "Case 13: confirm dialog must open modally");
            auto *okBtn = modal->findChild<QPushButton *>(QStringLiteral("styledMessageOkButton"));
            auto *cancelBtn = modal->findChild<QPushButton *>(QStringLiteral("styledMessageCancelButton"));
            require(okBtn && okBtn->text() == QStringLiteral("OK"), "Case 13: OK button missing");
            require(cancelBtn && cancelBtn->text() == QStringLiteral("Cancel"), "Case 13: Cancel button missing");
            okBtn->click();
        });
        require(StyledMessageDialog::confirm(&window,
                                             QStringLiteral("安全提示"),
                                             QStringLiteral("电机将启动，请注意安全")),
                "Case 13: clicking OK must return true");

        QTimer::singleShot(10, [&]() {
            QWidget *modal = QApplication::activeModalWidget();
            require(modal != nullptr, "Case 13: confirm dialog must open modally (cancel case)");
            auto *cancelBtn = modal->findChild<QPushButton *>(QStringLiteral("styledMessageCancelButton"));
            require(cancelBtn != nullptr, "Case 13: Cancel button missing");
            cancelBtn->click();
        });
        require(!StyledMessageDialog::confirm(&window,
                                              QStringLiteral("安全提示"),
                                              QStringLiteral("启用q轴扫频，请确保电机已锁轴")),
                "Case 13: clicking Cancel must return false");

        // Case 14: Pre-calibration confirmation prompts and Sensorless <-> Anticogging mutual exclusion
        require(window.calibrationStartConfirmPrompt(0).isEmpty() &&
                window.calibrationStartConfirmPrompt(1).isEmpty() &&
                window.calibrationStartConfirmPrompt(2).isEmpty(),
                "Case 14: closed-loop running modes must not show calibration start prompt");
        require(window.calibrationStartConfirmPrompt(3).contains(QStringLiteral("空载")),
                "Case 14: Motor Identification prompt must state no-load prerequisite");
        require(window.calibrationStartConfirmPrompt(4).contains(QStringLiteral("编码器")),
                "Case 14: Encoder Calibration prompt must state encoder prerequisite");
        const auto anticogPrompt = window.calibrationStartConfirmPrompt(5);
        require(anticogPrompt.contains(QStringLiteral("空载")) &&
                anticogPrompt.contains(QStringLiteral("编码器校准")) &&
                anticogPrompt.contains(QStringLiteral("Calib Current")) &&
                anticogPrompt.contains(QStringLiteral("仅按")) && anticogPrompt.contains("正反转"),
                "Case 14: Anticogging Calibration prompt must state prerequisites");
        QTimer::singleShot(10, [&] {
            auto *modal = QApplication::activeModalWidget();
            require(modal, "missing calibration confirmation");
            auto *ok = modal->findChild<QPushButton *>("styledMessageOkButton");
            for (auto *label : modal->findChildren<QLabel *>()) {
                if (!label->text().contains("Calib Current")) continue;
                require(ok && label->height() >= label->heightForWidth(label->width())
                        && label->geometry().bottom() < ok->geometry().top(), "clipped calibration prompt");
                modal->close();
                return;
            }
            require(false, "missing calibration text");
        });
        StyledMessageDialog::confirm(&window, "安全提示", anticogPrompt);

        window.syncParameterUiValueByKey(QStringLiteral("Sensorless enable"), 1.0);
        window.syncParameterUiValueByKey(QStringLiteral("Anticogging enable"), 0.0);
        QTimer::singleShot(10, [&]() {
            if (QWidget *modal = QApplication::activeModalWidget()) {
                modal->close();
            }
        });
        require(window.checkAndHandleSensorlessMtpaConflict(QStringLiteral("Anticogging enable"), 1.0, nullptr),
                "Case 14: enabling Anticogging while Sensorless is enabled must report conflict");
        double anticogVal = -1.0;
        require(window.readParameterUiValueByKey(QStringLiteral("Anticogging enable"), &anticogVal) &&
                anticogVal < 0.5,
                "Case 14: Anticogging must remain disabled after conflict");

        window.syncParameterUiValueByKey(QStringLiteral("Sensorless enable"), 0.0);
        window.syncParameterUiValueByKey(QStringLiteral("Anticogging enable"), 1.0);
        QTimer::singleShot(10, [&]() {
            if (QWidget *modal = QApplication::activeModalWidget()) {
                modal->close();
            }
        });
        require(window.checkAndHandleSensorlessMtpaConflict(QStringLiteral("Sensorless enable"), 1.0, nullptr),
                "Case 14: enabling Sensorless while Anticogging is enabled must report conflict");
        double sensorlessVal = -1.0;
        require(window.readParameterUiValueByKey(QStringLiteral("Sensorless enable"), &sensorlessVal) &&
                sensorlessVal < 0.5,
                "Case 14: Sensorless must remain disabled after conflict");
        window.syncParameterUiValueByKey(QStringLiteral("Anticogging enable"), 0.0);

        startWarnings();
        std::printf("All SetpointSafetyTest checks passed.\n");
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    SetpointSafetyTest::run();
    return 0;
}

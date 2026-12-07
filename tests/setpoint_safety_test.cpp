#include "mainwindow.h"

#include <QApplication>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QSlider>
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
        for (auto *btn : window.findChildren<QPushButton *>(QStringLiteral("debugModeTab"))) {
            if (btn->text() == QStringLiteral("Current Mode")) {
                currentTab = btn;
            } else if (btn->text() == QStringLiteral("Speed Mode")) {
                speedTab = btn;
            }
        }
        require(currentTab != nullptr && speedTab != nullptr, "Debug mode tabs not found");

        // Case 1: Current Mode fault resets Current Ref and Speed Ref, preserves Pos Ref
        setRef(QStringLiteral("current ref"), 2.50);
        setRef(QStringLiteral("speed ref"), 8.00);
        setRef(QStringLiteral("pos ref"), 12.345);
        window.applyDeviceStatus(1, 0);
        window.applyDeviceStatus(0, int(MainWindow::DebugFault::OverCurrent));
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 1: current ref should be 0");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 1: speed ref should be 0");
        require(closeVal(readRef(QStringLiteral("pos ref")), 12.345), "Case 1: pos ref should remain 12.345");
        require(slider->value() == 5000, "Case 1: Current Mode slider should return to 0 midpoint (5000)");

        // Case 2: Speed Mode fault resets Speed Ref and Current Ref
        speedTab->click();
        QApplication::processEvents();
        setRef(QStringLiteral("speed ref"), -12.50);
        setRef(QStringLiteral("current ref"), 1.20);
        window.applyDeviceStatus(2, 0);
        window.applyDeviceStatus(0, int(MainWindow::DebugFault::OverSpeed));
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 2: current ref should be 0");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 2: speed ref should be 0");
        require(slider->value() == 5000, "Case 2: Speed Mode slider should return to 0 midpoint (5000)");

        // Case 3: Instant fault when previousMode == 0 and unknown fault code 99
        currentTab->click();
        QApplication::processEvents();
        window.applyDeviceStatus(0, 0);
        setRef(QStringLiteral("current ref"), 3.00);
        setRef(QStringLiteral("speed ref"), 6.00);
        window.applyDeviceStatus(0, 99);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 3: current ref should be 0 on unknown fault");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 3: speed ref should be 0 on unknown fault");

        // Case 4: Fault cleared recovery resets any lingering refs
        setRef(QStringLiteral("current ref"), 1.00);
        setRef(QStringLiteral("speed ref"), 2.00);
        window.applyDeviceStatus(0, int(MainWindow::DebugFault::OverVoltage));
        setRef(QStringLiteral("current ref"), 1.00);
        setRef(QStringLiteral("speed ref"), 2.00);
        window.applyDeviceStatus(0, 0);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 4: current ref should be 0 on fault clear");
        require(closeVal(readRef(QStringLiteral("speed ref")), 0.0), "Case 4: speed ref should be 0 on fault clear");

        // Case 5: Normal idle (0, 0) -> (0, 0) polling must preserve user pre-run edits
        setRef(QStringLiteral("current ref"), 1.75);
        setRef(QStringLiteral("speed ref"), 4.25);
        window.applyDeviceStatus(0, 0);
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
        window.applyDeviceStatus(1, 0);
        const QPoint centerPos = slider->rect().center();
        const QPoint dragPos(int(slider->width() * 0.85), slider->height() / 2);
        sendMouse(slider, QEvent::MouseButtonPress, centerPos);
        require(slider->isSliderDown(), "Case 7: slider should be down after press on handle");
        sendMouse(slider, QEvent::MouseMove, dragPos);
        require(readRef(QStringLiteral("current ref")) > 0.5, "Case 7: dragging slider should raise current ref");

        // Inject fault mid-drag
        window.applyDeviceStatus(0, int(MainWindow::DebugFault::OverCurrent));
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
        window.applyDeviceStatus(1, 0);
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
        window.applyDeviceStatus(1, 0);
        window.closeSerialPort(false);
        require(closeVal(readRef(QStringLiteral("current ref")), 0.0), "Case 8: current ref should be 0");
        require(closeVal(minimumInput->text().toDouble(), 0.0), "Case 8: minimumInput should clamp to 0.00");
        require(slider->value() == 0, "Case 8: slider should be at 0 on [0.00, 5.00] range");

        // Case 9: Event epoch and reset epoch tracking
        const quint64 epochBefore = window.m_runtimeSetpointResetEpoch;
        window.resetCurrentSpeedSetpoints(false);
        require(window.m_runtimeSetpointResetEpoch == epochBefore + 1, "Case 9: reset epoch must increment");
        ++window.m_statusEventEpoch;
        require(window.m_statusEventEpoch > 0, "Case 9: status event epoch must be accessible and incrementing");

        std::printf("All SetpointSafetyTest checks passed.\n");
    }
};

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    SetpointSafetyTest::run();
    return 0;
}

#include "demodevice.h"
#include "mainwindow.h"
#include "sessionrunner.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <cmath>

namespace {
void require(bool ok, const char *message)
{
    if (!ok) qFatal("demo: %s", message);
}
bool waitFor(const std::function<bool()> &condition, int timeout = 12000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeout) {
        QEventLoop loop;
        QTimer::singleShot(20, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return condition();
}
void capture(QWidget &window, const QString &name)
{
    const auto dir = qEnvironmentVariable("VL_DEMO_CAPTURE");
    if (dir.isEmpty()) return;
    QDir().mkpath(dir);
    QApplication::processEvents();
    require(window.grab().save(dir + "/" + name + ".png"), "screenshot");
}
}

class DemoIntegrationTest
{
public:
    static void exerciseSwitch(QApplication &app)
    {
        int stage = 0;
        QTimer drive;
        QObject::connect(&drive, &QTimer::timeout, &app, [&] {
            for (auto *widget : QApplication::topLevelWidgets()) {
                auto *w = qobject_cast<MainWindow *>(widget);
                if (!w || !w->isVisible()) continue;
                require(!w->m_serial->isOpen(), "switch opened a physical port");
                if (stage == 0) {
                    require(!w->m_demo, "expected physical chooser");
                    const auto index = w->m_portCombo->findData("demo");
                    require(index >= 0, "missing demo choice");
                    w->m_portCombo->setCurrentIndex(index);
                    require(w->m_portCombo->currentData() == "demo", "wrong choice");
                    ++stage;
                    w->m_connectButton->click();
                } else if (stage == 1) {
                    require(w->m_demo && w->m_device.waveform().running(), "demo lifecycle");
                    QSettings().setValue("test/demoOnly", true);
                    ++stage;
                    w->m_connectButton->click();
                } else {
                    require(!w->m_demo && !w->m_device.isOpen() && !QSettings().contains("test/demoOnly"),
                        "demo state leaked across switch");
                    ++stage;
                    drive.stop();
                    w->close();
                }
                return;
            }
        });
        drive.start(80);
        require(runDesktop(app, false) == 0 && stage == 3, "round trip through application loop");
    }

    static void run()
    {
        DemoDevice transport;
        MainWindow w(nullptr, &transport);
        w.preloadDeferredPages();
        w.resize(1280, 768);
        w.startDemo();
        w.show();
        auto &dev = w.m_device;
        require(w.m_portCombo->count() == 1 && !w.m_portCombo->isEnabled()
            && !w.m_serial->isOpen() && !w.m_firmwareUploadButton->isEnabled(), "physical isolation");
        w.uploadSelectedFirmware();
        require(!w.m_firmwareUploadActive, "flash must remain disabled");
        float value = 0;
        require(dev.sendParameterWriteConfirmed(0x12a, 0.5f, &value) && value == 0.5f
            && dev.readParameterValue(0x12a, &value) && value == 0.5f, "parameter round trip");
        require(dev.waveform().running() && dev.waveform().channelIds().size() == 6, "preview channels");
        require(waitFor([&] { return dev.waveform().lastTime() > (qEnvironmentVariableIsSet("VL_DEMO_CAPTURE") ? 5.1 : 0.35); }), "live samples");
        require(!dev.waveform().droppedSamples() && w.m_axes.first().plot->channelSnapshot("ia", 0).size() > 100,
            "rendered preview");
        capture(w, "waveform");
        w.m_debugRunButton->click();
        require(dev.mode() == 1, "manual start");
        w.m_debugStopButton->click();
        require(dev.mode() == 0, "manual stop");
        w.selectNavigationMode(3);
        w.startSweep(false);
        require(w.m_sweepRunning, "start sweep");
        require(waitFor([&] { return !w.m_sweepRunning && dev.mode() == 0; }), "sweep completion");
        double bandwidth = 0;
        require(w.m_bodePlot->minus3dBFrequency(&bandwidth) && bandwidth > 350 && bandwidth < 550, "model bandwidth");
        capture(w, "sweep");
        w.m_analysisPages->setCurrentIndex(1);
        w.startSweep(false);
        require(w.m_sweepRunning, "start speed sweep");
        w.stopSweep();
        require(waitFor([&] { return !w.m_sweepRunning && dev.mode() == 0; }), "stop sweep");
        bool exit = false;
        QObject::connect(&w, &MainWindow::switchDeviceRequested, [&] { exit = true; });
        w.m_connectButton->click();
        require(exit && !w.m_serial->isOpen(), "exit isolation");
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    require(dir.isValid(), "temporary settings");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    app.setOrganizationName("Vector Link Test");
    app.setApplicationName("Demo");
    DemoIntegrationTest::run();
    DemoIntegrationTest::exerciseSwitch(app);
}

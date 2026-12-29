#include "demodevice.h"
#include "mainwindow.h"
#include "parameter_catalog.h"
#include "sessionrunner.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLineEdit>
#include <QSettings>
#include <QSlider>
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
    static void exerciseConnectionReadback()
    {
        DemoDevice transport;
        MainWindow w(nullptr, &transport);
        int writes = 0, dialogs = 0;
        QObject::connect(&w.m_device, &DeviceSession::parameterWriteStarted, &w,
                         [&](quint16) { ++writes; });
        QTimer dismiss;
        QObject::connect(&dismiss, &QTimer::timeout, &w, [&] {
            if (auto *modal = QApplication::activeModalWidget()) {
                ++dialogs;
                modal->close();
            }
        });
        dismiss.start(10);
        for (int value : {120, 180}) {
            for (auto id : {0x011C, 0x0128, 0x0149})
                require(w.m_device.sendParameterWriteConfirmed(id, value), "seed connection");
            require(w.m_device.sendParameterWriteConfirmed(0x0129, 3), "seed runtime reference");
            writes = 0;
            w.finishDeviceConnection();
            for (auto key : {QStringLiteral("max speed"), QStringLiteral("current bandwidth"),
                             QStringLiteral("analysis/%1").arg(0x0149)}) {
                double actual;
                require(w.readParameterUiValueByKey(key, &actual) && actual == value, "connection readback");
            }
            double speed;
            require(w.readParameterUiValueByKey("speed ref", &speed) && speed == 0, "safe reference");
            require(!writes && !dialogs, "silent read-only connection");
            w.updateSerialState(false);
            w.m_device.resetTransport();
        }
        require(w.m_device.sendParameterWriteConfirmed(0x011C, 190), "seed failed readback");
        auto &last = w.m_parameterBindings.last();
        const auto original = last.paramId;
        last.paramId = 0xffff;
        writes = 0;
        w.finishDeviceConnection();
        last.paramId = original;
        double actual;
        require(!dialogs && !writes && w.readParameterUiValueByKey("max speed", &actual)
                && actual == 180 && w.m_paramUploadAllButton->isEnabled(), "discard partial readback");
        w.m_paramUploadAllButton->click();
        require(dialogs == 1 && w.readParameterUiValueByKey("max speed", &actual)
                && actual == 190, "manual read keeps confirmation");
    }

    static void exerciseNumericEdits()
    {
        DemoDevice transport;
        MainWindow w(nullptr, &transport);
        w.preloadDeferredPages();
        int writes = 0;
        QObject::connect(&w.m_device, &DeviceSession::parameterWriteStarted, &w,
                         [&](quint16) { ++writes; });
        QTimer dismiss;
        QObject::connect(&dismiss, &QTimer::timeout, &w, [] {
            if (auto *modal = QApplication::activeModalWidget()) modal->close();
        });
        dismiss.start(10);
        auto editor = [&](int id, const QString &name) -> QLineEdit * {
            for (auto *input : w.findChildren<QLineEdit *>(name))
                if (input->property("gainParamId").toInt() == id) return input;
            qFatal("missing numeric editor %x", id);
        };
        auto reject = [&](QLineEdit *input, const QString &text) {
            const auto before = input->text();
            const int count = writes;
            input->setText(text);
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(input, &enter);
            require(input->text() == before && writes == count, "invalid edit rolled back without writing");
        };
        auto *bw = editor(0x128, "debugParamInput");
        for (int hz : {10, 1500}) {
            const int count = writes;
            bw->setText(QString::number(hz));
            bw->editingFinished();
            float readback = 0;
            require(writes == count + 1 && w.m_device.readParameterValue(0x128, &readback)
                    && readback == hz, "current bandwidth endpoints");
            reject(bw, "1501");
            reject(bw, "9");
            reject(bw, "");
        }
        w.syncParameterUiValueByKey("current bandwidth", 625);
        reject(bw, "1600");
        require(bw->text().toInt() == 625, "rollback follows device readback");
        for (const auto &text : {QStringLiteral("1700"), QStringLiteral("-")}) {
            const int count = writes;
            bw->selectAll();
            bw->insert(text);
            QFocusEvent leave(QEvent::FocusOut, Qt::TabFocusReason);
            QApplication::sendEvent(bw, &leave);
            require(writes == count && bw->text() == "625", "tab away restores without writing");
        }
        w.syncParameterUiValueByKey("current output limit", 2);
        w.syncParameterUiValueByKey("current ref", -1.25);
        reject(editor(0x135, "debugParamInput"), "-2.01");
        reject(editor(0x101, "paramEditInput"), "-0.1");
        reject(editor(0x109, "paramEditInput"), "32769");
        reject(editor(0x13f, "paramEditInput"), "10.01");
        w.syncParameterUiValueByKey("max speed", 55);
        reject(editor(0x146, "debugParamInput"), "-55.1");
        reject(editor(0x147, "debugParamInput"), "-1");
        auto *pole = editor(0x100, "paramEditInput");
        pole->setText("11");
        pole->editingFinished();
        require(pole->text() == "11", "updated pole pairs");
        pole->setText("22");
        const int count = writes;
        w.downloadAllParameters();
        require(writes == count, "batch rejected before any writes");
        pole->editingFinished();
        require(pole->text() == "11", "parameter restored");
        pole->setText("23");
        pole->parentWidget()->findChild<QPushButton *>("paramStepButton")->click();
        require(writes == count && pole->text() == "11", "step cannot clamp an invalid value");
        auto *end = editor(0x149, "debugParamInput");
        end->setText("2100");
        end->editingFinished();
        reject(end, "4001");
        require(end->text().toDouble() == 2100, "local sweep setting restored");
        w.restoreDefaultParameters();
        reject(bw, "1");
        require(bw->text() == "100", "rollback follows default restoration");
    }

    static void exerciseRestore()
    {
        DemoDevice transport;
        MainWindow w(nullptr, &transport);
        w.preloadDeferredPages();
        auto &device = w.m_device;
        QMap<quint16, float> expected;
        for (const auto &d : VectorLinkParameters::all()) {
            if (!d.editable || d.id >= 0x8000) continue;
            float value;
            require(device.readParameterValue(d.id, &value), "default baseline");
            // The demo starts with an identified motor, unlike factory defaults.
            expected[d.id] = (d.id >= 0x101 && d.id <= 0x104) ? 0.f : value;
        }
        require(expected.size() == 73 && w.m_analysisParams.size() == 16, "editable device fields");
        const QMap<quint16, float> previous = {
            {0x128, 300}, {0x12a, 0.01f}, {0x12b, 0.2f},
            {0x12d, 100}, {0x12e, 100}, {0x130, 0.0624f},
        };
        for (auto it = previous.cbegin(); it != previous.cend(); ++it)
            require(device.sendParameterWriteConfirmed(it.key(), it.value()), "seed non-default device");
        QMap<quint16, int> writes;
        QObject::connect(&device, &DeviceSession::parameterWriteStarted, &w,
                         [&](quint16 id) { ++writes[id]; });
        for (const auto &binding : std::as_const(w.m_parameterBindings)) {
            if (binding.writable) binding.writeUiValue(expected[binding.paramId] == 0 ? 1 : 0);
        }
        for (const auto &field : std::as_const(w.m_extraDefaults))
            w.syncParameterUiValueByKey(field.key, field.value == 0 ? 1 : 0);
        w.syncParameterUiValueByKey("analysis/axis_select", 0);
        w.syncParameterUiValueByKey("current bandwidth", 300);
        w.syncParameterUiValueByKey("speed kp", 0.01);
        w.syncParameterUiValueByKey("speed ki", 0.2);
        w.syncParameterUiValueByKey("speed acc", 100);
        w.syncParameterUiValueByKey("speed dec", 100);
        w.syncParameterUiValueByKey("pos zero point", 0.062);
        w.m_analysisResults[0].pm->setText("57.1");
        w.m_paramDefaultButton->click();
        require(writes.isEmpty(), "restore must be local");
        require(w.m_analysisCurrentAxisId && w.m_analysisResults[0].pm->text() == "57.1",
                "restore axis without clearing measurements");
        for (const auto &b : std::as_const(w.m_analysisParams)) {
            if (b.paramId == 0x153 || b.paramId == 0x154) require(b.input->isEnabled(), "Id active");
            if (b.paramId == 0x144 || b.paramId == 0x145) require(!b.input->isEnabled(), "Iq inactive");
        }
        for (auto it = w.m_extraDefaults.cbegin(); it != w.m_extraDefaults.cend(); ++it) {
            for (const auto &b : std::as_const(w.m_parameterUiBindings)) {
                if (b.key != it->key || !b.readUiValue) continue;
                double value;
                require(b.readUiValue(&value) && float(value) == expected.value(it.key()),
                        "shared debug and analysis defaults");
            }
        }
        auto *slider = w.findChild<QSlider *>("debugSetpointSlider");
        require(slider && slider->value() * 2 == slider->maximum(), "reference centered");
        auto save = [&] {
            QTimer dismiss;
            QObject::connect(&dismiss, &QTimer::timeout, &w, [] {
                if (auto *modal = QApplication::activeModalWidget()) modal->close();
            });
            dismiss.start(10);
            w.m_paramDownloadAllButton->click();
        };
        w.m_sweepRunning = true;
        save();
        require(writes.isEmpty() && w.m_defaultsPendingSave, "no writes during sweep");
        w.m_sweepRunning = false;
        save();
        require(writes.value(0) == 1 && !w.m_defaultsPendingSave, "explicit save commits once");
        for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
            float value;
            require(writes.contains(it.key()) && device.readParameterValue(it.key(), &value)
                    && value == it.value(), "saved device default");
        }
        require(writes.value(0x12a) == 1 && writes.value(0x130) == 1, "shared gain and position zero");
        writes.clear();
        save();
        require(writes.value(0) == 1 && !writes.contains(0x130) && !writes.contains(0x135)
                && !writes.contains(0x153), "ordinary save does not replay a restore");
        writes.clear();
        w.m_paramDefaultButton->click();
        w.syncParameterUiValueByKey("speed ref", 3);
        save();
        double speed = 0;
        require(!writes.contains(0x129) && writes.value(0x130) == 1
                && w.readParameterUiValueByKey("speed ref", &speed) && speed == 3,
                "preserve later edits without sending a nonzero reference");
    }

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
        w.syncParameterUiValueByKey("analysis/327", 0);
        w.startSweep(false);
        require(!w.m_sweepRunning && dev.mode() == 0 && w.m_analysisStatusLabel->text().contains("Speed Ref sin"),
            "zero amplitude rejected before arming");
        w.syncParameterUiValueByKey("analysis/327", 1);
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
    DemoIntegrationTest::exerciseConnectionReadback();
    DemoIntegrationTest::exerciseNumericEdits();
    DemoIntegrationTest::exerciseRestore();
    DemoIntegrationTest::run();
    DemoIntegrationTest::exerciseSwitch(app);
}

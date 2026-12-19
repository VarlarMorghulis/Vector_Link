#include "sessionrunner.h"
#include "demodevice.h"
#include "mainwindow.h"

#include <QApplication>
#include <memory>

int runDesktop(QApplication &a, bool demo)
{
    // A mode switch destroys the entire old session, its timers, widgets and
    // MCP client before creating the other transport. Never reuse demo values.
    QByteArray geometry;
    for (;;) {
        QApplication::setApplicationName(demo ? "Vector Link Demo" : "Vector Link");
        auto simulation = demo ? std::make_unique<DemoDevice>() : nullptr;
        MainWindow window(nullptr, simulation.get());
        window.preloadDeferredPages();
        if (!geometry.isEmpty())
            window.restoreGeometry(geometry);
        if (simulation)
            window.startDemo();
        bool switching = false;
        QObject::connect(&window, &MainWindow::switchDeviceRequested, &window, [&] {
            switching = true;
            a.exit();
        });
        window.show();
        window.raise();
        const int code = a.exec();
        if (!switching) return code;
        geometry = window.saveGeometry();
        demo = !demo;
    }
}

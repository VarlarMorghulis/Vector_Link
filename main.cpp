#include "mainwindow.h"
#include "splashscreen.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    QApplication::setApplicationName("Vector Link");
    QApplication::setOrganizationName("Vector Mini");
    QApplication::setWindowIcon(QIcon(":/app_black.png"));

    auto *splash = new SplashScreen;
    MainWindow w;
    QObject::connect(splash, &SplashScreen::finished, &w, [&w]() {
        w.show();
        w.raise();
        w.activateWindow();
    });
    splash->start();

    return a.exec();
}

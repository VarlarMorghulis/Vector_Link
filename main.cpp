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
    QObject::connect(splash, &SplashScreen::finished, &a, []() {
        auto *window = new MainWindow;
        window->setAttribute(Qt::WA_DeleteOnClose);
        window->show();
        window->raise();
        window->activateWindow();
    });
    splash->start();

    return a.exec();
}

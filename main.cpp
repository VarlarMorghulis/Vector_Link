#include "mainwindow.h"

#include <QApplication>
#include <QIcon>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);

    QApplication a(argc, argv);
    QApplication::setApplicationName("Vector Link");
    QApplication::setOrganizationName("Vector Mini");
    QApplication::setWindowIcon(QIcon(":/app_white.png"));

    MainWindow::beginStartupPopupSuppression();
    QObject::connect(&a, &QApplication::aboutToQuit, []() {
        MainWindow::endStartupPopupSuppression();
    });

    auto *window = new MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->preloadDeferredPages();
    window->show();
    window->raise();

    QTimer::singleShot(700, window, []() {
        MainWindow::endStartupPopupSuppression();
    });

    return a.exec();
}

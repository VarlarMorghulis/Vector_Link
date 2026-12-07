#include "mainwindow.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);

    QApplication a(argc, argv);
    QApplication::setApplicationName("Vector Link");
    QApplication::setApplicationVersion(QStringLiteral(VECTOR_LINK_VERSION));
    QApplication::setOrganizationName("Vector Mini");
    QApplication::setWindowIcon(QIcon(":/app_white.png"));

    auto *window = new MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->preloadDeferredPages();
    window->show();
    window->raise();

    return a.exec();
}

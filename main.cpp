#include "mainwindow.h"
#include "mcpbridge.h"

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char *argv[])
{
    if (argc >= 2 && QByteArray(argv[1]) == "--export-ai-kit") {
        QCoreApplication app(argc, argv);
        const auto args = app.arguments();
        if (args.size() != 3 || !QFileInfo(args[2]).isAbsolute() || !args[2].endsWith(".zip", Qt::CaseInsensitive))
            return 2;
        // Unlike the interactive Save As dialog, unattended export must never overwrite a file.
        return QFile::copy(":/agent/Vector_Link_AI_Kit.zip", args[2]) ? 0 : 1;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--mcp") {
        QCoreApplication app(argc, argv);
        return McpServer::stdio();
    }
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

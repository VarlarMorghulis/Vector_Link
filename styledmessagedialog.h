#ifndef STYLEDMESSAGEDIALOG_H
#define STYLEDMESSAGEDIALOG_H

#include <QString>

class QWidget;
class QDialog;

class StyledMessageDialog
{
public:
    static QDialog *createNotice(QWidget *parent, const QString &title, const QString &description);
    static void warning(QWidget *parent, const QString &type, const QString &description);
    static void information(QWidget *parent, const QString &type, const QString &description);
    static void detail(QWidget *parent, const QString &parameter, const QString &description);
    static bool confirm(QWidget *parent,
                        const QString &type,
                        const QString &description,
                        const QString &okText = QStringLiteral("OK"),
                        const QString &cancelText = QStringLiteral("Cancel"));

private:
    enum class Kind {
        Warning,
        Information,
        Detail,
    };

    static void show(QWidget *parent, Kind kind, const QString &title, const QString &description);
};

#endif // STYLEDMESSAGEDIALOG_H

#ifndef STYLEDMESSAGEDIALOG_H
#define STYLEDMESSAGEDIALOG_H

#include <QString>

class QWidget;

class StyledMessageDialog
{
public:
    static void warning(QWidget *parent, const QString &type, const QString &description);
    static void information(QWidget *parent, const QString &type, const QString &description);
    static void detail(QWidget *parent, const QString &parameter, const QString &description);

private:
    enum class Kind {
        Warning,
        Information,
        Detail,
    };

    static void show(QWidget *parent, Kind kind, const QString &title, const QString &description);
};

#endif // STYLEDMESSAGEDIALOG_H

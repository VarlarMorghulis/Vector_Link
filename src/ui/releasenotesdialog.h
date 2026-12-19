#ifndef RELEASENOTESDIALOG_H
#define RELEASENOTESDIALOG_H

#include "appupdater.h"

#include <QString>

class QWidget;

class ReleaseNotesDialog
{
public:
    static void show(QWidget *parent,
                     const QString &currentVersion,
                     const UpdateReleaseInfo &latestRelease);
};

#endif // RELEASENOTESDIALOG_H

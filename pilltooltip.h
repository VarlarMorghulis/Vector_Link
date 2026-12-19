#pragma once

#include <QPoint>
#include <QString>

class QApplication;
class QWidget;

namespace PillToolTip
{
void install(QApplication *app = nullptr);
void showText(const QPoint &globalPos, const QString &text, QWidget *anchor = nullptr);
void hideText();
bool isVisible();
QWidget *popupWidget();
QString currentText();
} // namespace PillToolTip

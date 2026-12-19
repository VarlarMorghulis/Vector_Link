#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

class QCPAxis;
class QCustomPlot;
class QToolButton;
class QWidget;

namespace WaveformUi {
constexpr int ButtonSize = 24;
constexpr int IconSize = 16;
constexpr int IconInset = 1;
constexpr int PlotLeftMargin = 58;
constexpr int PlotRightMargin = 52;

QPixmap iconPixmap(const QString &path, const QColor &color, int logicalSize = IconSize);
QIcon icon(const QString &path, const QColor &normal = QColor("#2d2d2d"));
QToolButton *makeButton(QWidget *parent, const QString &path, const QString &tooltip,
                        bool checkable = false);
void styleAxis(QCPAxis *axis);
void configurePlotRendering(QCustomPlot *plot);
}

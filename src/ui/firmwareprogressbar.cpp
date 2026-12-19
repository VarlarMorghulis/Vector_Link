#include "firmwareprogressbar.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>

FirmwareProgressBar::FirmwareProgressBar(QWidget *parent)
    : QProgressBar(parent)
{
    setTextVisible(true);
    setMinimumHeight(26);
}

QSize FirmwareProgressBar::sizeHint() const
{
    return {280, 26};
}

QSize FirmwareProgressBar::minimumSizeHint() const
{
    return {120, 26};
}

void FirmwareProgressBar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF trackRect = rect().adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = 4.0;

    QPainterPath trackPath;
    trackPath.addRoundedRect(trackRect, radius, radius);

    painter.fillPath(trackPath, Qt::white);

    const int range = maximum() - minimum();
    const double ratio = range > 0
                             ? qBound(0.0, double(value() - minimum()) / double(range), 1.0)
                             : 0.0;

    QRectF chunkRect = trackRect.adjusted(1.0, 1.0, -1.0, -1.0);
    chunkRect.setWidth(qFloor(chunkRect.width() * ratio));
    if (chunkRect.width() > 0.0) {
        painter.save();
        painter.setClipPath(trackPath);
        painter.fillRect(chunkRect, QColor(17, 24, 39));
        painter.restore();
    }

    painter.setPen(QPen(QColor(17, 24, 39), 1.0));
    painter.drawPath(trackPath);

    const QRect textRect = rect().adjusted(6, 0, -6, 0);
    const QString progressText = text();

    painter.setPen(QColor(17, 24, 39));
    painter.drawText(textRect, Qt::AlignCenter, progressText);

    if (chunkRect.width() > 0.0) {
        painter.save();
        painter.setClipRect(chunkRect.adjusted(-1.0, -1.0, 0.0, 1.0));
        painter.setPen(Qt::white);
        painter.drawText(textRect, Qt::AlignCenter, progressText);
        painter.restore();
    }
}

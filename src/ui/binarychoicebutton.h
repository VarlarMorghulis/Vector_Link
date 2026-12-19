#pragma once

#include <QAbstractButton>
#include <QPainter>

class BinaryChoiceButton final : public QAbstractButton
{
public:
    explicit BinaryChoiceButton(QWidget *parent = nullptr)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(18, 18);
    }

    QSize sizeHint() const override
    {
        return QSize(18, 18);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const qreal side = qMin(width(), height()) - 4.0;
        const QPointF center(width() / 2.0, height() / 2.0);
        const QRectF outer(center.x() - side / 2.0,
                           center.y() - side / 2.0,
                           side,
                           side);

        const QColor dotColor = isEnabled() ? QColor(17, 24, 39) : QColor(148, 163, 184);
        if (isChecked()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(dotColor);
            painter.drawEllipse(outer);

            const qreal innerSide = side * 0.42;
            painter.setBrush(Qt::white);
            painter.drawEllipse(QRectF(center.x() - innerSide / 2.0,
                                       center.y() - innerSide / 2.0,
                                       innerSide,
                                       innerSide));
            return;
        }

        QPen pen(dotColor);
        pen.setWidthF(1.2);
        painter.setPen(pen);
        painter.setBrush(Qt::white);
        painter.drawEllipse(outer.adjusted(0.6, 0.6, -0.6, -0.6));
    }
};

#include "plotwidget.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>

AxisPlotWidget::AxisPlotWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(180);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void AxisPlotWidget::setAxisInfo(const QString &title, const QString &unit)
{
    m_title = title;
    m_unit = unit;
    setWindowTitle(title);
    update();
}

void AxisPlotWidget::setAvailableChannels(const QList<PlotChannel> &channels)
{
    m_availableChannels = channels;
    update();
}

void AxisPlotWidget::setEnabledChannels(const QStringList &channels)
{
    m_enabledChannels = channels;
    update();
}

QStringList AxisPlotWidget::enabledChannels() const
{
    return m_enabledChannels;
}

PlotChannel AxisPlotWidget::channelByName(const QString &name) const
{
    for (const auto &channel : m_availableChannels) {
        if (channel.name == name) {
            return channel;
        }
    }

    return {name, name, QColor("#2563eb")};
}

QVector<QPointF> AxisPlotWidget::makeSeries(const QRectF &rect, int index) const
{
    QVector<QPointF> points;
    const int count = 220;
    const double phase = index * 0.82;
    const double amp = rect.height() * (0.18 + 0.035 * (index % 3));
    const double center = rect.center().y() + (index - 1.5) * rect.height() * 0.035;

    points.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(i) / (count - 1);
        const double x = rect.left() + t * rect.width();
        double y = center;

        if (m_title == "Axis 1") {
            const double ramp = qBound(0.0, (t - 0.12) / 0.34, 1.0);
            const double fall = t > 0.88 ? (t - 0.88) / 0.12 : 0.0;
            y = rect.bottom() - rect.height() * (0.25 + 0.45 * ramp - 0.18 * fall);
            y += qSin(t * 8.0 + phase) * rect.height() * 0.015;
        } else if (m_title == "Axis 2") {
            y = rect.center().y() + rect.height() * 0.28 * qCos(t * M_PI * 1.25 + phase);
            y -= rect.height() * 0.42 * t;
            if (index == 1) {
                y = rect.center().y();
            }
        } else {
            if (index == 3 || index == 4) {
                y = rect.center().y() - rect.height() * 0.12 + qSin(t * M_PI * 2.2 + phase) * rect.height() * 0.035;
            } else {
                y += qSin(t * M_PI * (5.8 - index * 0.48) + phase) * amp;
            }
        }

        points.append(QPointF(x, y));
    }

    return points;
}

void AxisPlotWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = rect().adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(QColor("#dce5f1"), 1));
    painter.setBrush(QColor("#ffffff"));
    painter.drawRoundedRect(bounds, 8, 8);

    const QRectF header(bounds.left(), bounds.top(), bounds.width(), 36);
    painter.setPen(QPen(QColor("#e8eef6"), 1));
    painter.drawLine(header.bottomLeft(), header.bottomRight());

    QFont titleFont = font();
    titleFont.setBold(true);
    painter.setFont(titleFont);
    painter.setPen(QColor("#111827"));
    painter.drawText(header.adjusted(12, 0, -12, 0), Qt::AlignVCenter | Qt::AlignLeft, m_title);

    int legendX = static_cast<int>(header.right()) - 12;
    QFont smallFont = font();
    smallFont.setPointSize(8);
    painter.setFont(smallFont);
    for (int i = m_enabledChannels.size() - 1; i >= 0; --i) {
        const PlotChannel channel = channelByName(m_enabledChannels.at(i));
        const int textW = painter.fontMetrics().horizontalAdvance(channel.label);
        legendX -= textW + 26;
        painter.setPen(QPen(channel.color, 2));
        painter.drawLine(legendX, header.center().y(), legendX + 14, header.center().y());
        painter.setPen(channel.color);
        painter.drawText(QRectF(legendX + 18, header.top(), textW + 2, header.height()),
                         Qt::AlignVCenter | Qt::AlignLeft,
                         channel.label);
    }

    const QRectF plotRect = bounds.adjusted(42, 52, -18, -26);

    painter.setPen(QPen(QColor("#eef3f8"), 1));
    for (int i = 0; i <= 8; ++i) {
        const double x = plotRect.left() + plotRect.width() * i / 8.0;
        painter.drawLine(QPointF(x, plotRect.top()), QPointF(x, plotRect.bottom()));
    }
    for (int i = 0; i <= 4; ++i) {
        const double y = plotRect.top() + plotRect.height() * i / 4.0;
        painter.drawLine(QPointF(plotRect.left(), y), QPointF(plotRect.right(), y));
    }

    painter.setPen(QPen(QColor("#cbd5e1"), 1));
    painter.drawLine(QPointF(plotRect.left(), plotRect.center().y()), QPointF(plotRect.right(), plotRect.center().y()));
    painter.drawLine(plotRect.bottomLeft(), plotRect.bottomRight());
    painter.drawLine(plotRect.bottomLeft(), plotRect.topLeft());

    painter.setPen(QColor("#94a3b8"));
    painter.setFont(smallFont);
    painter.drawText(QRectF(bounds.left() + 12, plotRect.top() - 8, 28, 18), Qt::AlignRight, m_unit);
    painter.drawText(QRectF(plotRect.right() - 48, plotRect.bottom() + 6, 48, 18), Qt::AlignRight, "100 ms");

    if (m_enabledChannels.isEmpty()) {
        painter.setPen(QColor("#94a3b8"));
        painter.drawText(plotRect, Qt::AlignCenter, "No channel");
        return;
    }

    for (int i = 0; i < m_enabledChannels.size(); ++i) {
        const PlotChannel channel = channelByName(m_enabledChannels.at(i));
        const QVector<QPointF> series = makeSeries(plotRect, i);
        QPainterPath path;
        if (!series.isEmpty()) {
            path.moveTo(series.first());
            for (int p = 1; p < series.size(); ++p) {
                path.lineTo(series.at(p));
            }
        }
        painter.setPen(QPen(channel.color, 2.0));
        painter.drawPath(path);
    }
}

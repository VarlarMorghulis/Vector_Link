#ifndef PLOTWIDGET_H
#define PLOTWIDGET_H

#include <QColor>
#include <QWidget>

struct PlotChannel
{
    QString name;
    QString label;
    QColor color;
};

class AxisPlotWidget : public QWidget
{
    Q_OBJECT

public:
    explicit AxisPlotWidget(QWidget *parent = nullptr);

    void setAxisInfo(const QString &title, const QString &unit);
    void setAvailableChannels(const QList<PlotChannel> &channels);
    void setEnabledChannels(const QStringList &channels);
    QStringList enabledChannels() const;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<PlotChannel> m_availableChannels;
    QStringList m_enabledChannels;
    QString m_title;
    QString m_unit;

    PlotChannel channelByName(const QString &name) const;
    QVector<QPointF> makeSeries(const QRectF &rect, int index) const;
};

#endif // PLOTWIDGET_H

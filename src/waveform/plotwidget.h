#ifndef PLOTWIDGET_H
#define PLOTWIDGET_H

#include <QColor>
#include <QHash>
#include <QSharedPointer>
#include <QWidget>
#include <limits>
#include "waveformuistyle.h"
#include "waveformcsv.h"

class QCPAxisTicker;
class QCPAxisTickerFixed;
class QCPGraph;
class QCustomPlot;

enum class PlotEncoderRequirement
{
    None,
    OnBoard,
    External,
};

struct PlotChannel
{
    QString name;
    QString label;
    QColor color;
    quint16 channelId = 0;
    bool rightAxis = false;
    PlotEncoderRequirement encoderRequirement = PlotEncoderRequirement::None;
};

struct PlotSeriesBatch
{
    QVector<double> keys;
    QVector<double> values;
};

struct PlotAppendResult
{
    bool leftAxisClipped = false;
    bool rightAxisClipped = false;
};

class AxisPlotWidget : public QWidget
{
    Q_OBJECT

public:
    static constexpr int PlotAreaLeftMargin = WaveformUi::PlotLeftMargin;
    static constexpr int PlotAreaRightMargin = WaveformUi::PlotRightMargin;

    explicit AxisPlotWidget(QWidget *parent = nullptr);
    void alignRightMarginWith(AxisPlotWidget *source);

    void setAxisInfo(const QString &title,
                     const QString &unit,
                     const QString &rightTitle = QString(),
                     const QString &rightUnit = QString());
    void setDefaultRanges(double leftLower,
                          double leftUpper,
                          double leftTick,
                          double rightLower = 0.0,
                          double rightUpper = 1.0,
                          double rightTick = 1.0);
    void setAutoScaleMinimumTickScale(double leftScale, double rightScale = -1.0);
    void setAvailableChannels(const QList<PlotChannel> &channels);
    void addChannel(const PlotChannel &channel);
    void removeChannel(const QString &key);
    void updateChannelStyle(const PlotChannel &channel);
    void setEnabledChannels(const QStringList &channels);
    QStringList enabledChannels() const;
    QVector<WaveformCsv::Sample> channelSnapshot(const QString &name, double minimumTime,
        double maximumTime = std::numeric_limits<double>::infinity()) const;
    bool hasEnabledData() const;
    PlotAppendResult appendSamples(const QHash<QString, PlotSeriesBatch> &series);
    void clearData();
    void trimBefore(double timeSeconds);
    void setTimeRange(double lower, double upper, bool notify = true);
    void setLatestTime(double latestTime);
    void followLatest(double requestedSpan, bool notify = true);
    double timeSpan() const;
    void setAutoScaleEnabled(bool enabled);
    void setZoomDirections(bool horizontal, bool vertical);
    void rescaleVisible();
    bool rescaleVisibleIfNeeded();
    bool expandVisibleIfClipped(bool leftAxisClipped, bool rightAxisClipped);
    void queueReplot();

signals:
    void userInteractionStarted();
    void userInteractionFinished(double timeSpan);
    void timeRangeChanged(double lower, double upper);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QList<PlotChannel> m_availableChannels;
    QStringList m_enabledChannels;
    QHash<QString, QCPGraph *> m_graphs;
    QCustomPlot *m_plot = nullptr;
    QSharedPointer<QCPAxisTickerFixed> m_xTicker;
    QSharedPointer<QCPAxisTicker> m_leftTicker;
    QSharedPointer<QCPAxisTicker> m_rightTicker;
    bool m_physicalRight = false;
    bool m_hasRightAxis = false;
    bool m_autoScaleEnabled = true;
    bool m_horizontalZoomEnabled = true;
    bool m_verticalZoomEnabled = true;
    double m_leftDefaultLower = -1.0;
    double m_leftDefaultUpper = 1.0;
    double m_leftDefaultTick = 1.0;
    double m_leftMinimumTickScale = 0.01;
    double m_rightDefaultLower = 0.0;
    double m_rightDefaultUpper = 1.0;
    double m_rightDefaultTick = 1.0;
    double m_rightMinimumTickScale = 0.01;
    double m_timeLower = 0.0;
    double m_timeUpper = 1.0;
    double m_latestTime = 0.0;
    bool m_applyingTimeRange = false;
    bool m_dragInteractionActive = false;

    static double niceTick(double value);
    void updateTimeTicker(double lower, double upper);
    void applyTimeRange(double lower, double upper, bool notify = true);
    bool rescaleAxis(bool rightAxis, bool onlyIfNeeded, bool clippingOnly = false);
};

class WaveTemperatureBar : public QWidget
{
    Q_OBJECT

public:
    explicit WaveTemperatureBar(QWidget *parent = nullptr);
    void setTemperature(double value);
    void setAvailable(bool available);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double m_temperature = 0.0;
    bool m_available = false;
};

#endif // PLOTWIDGET_H

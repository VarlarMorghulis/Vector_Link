#include <limits>
#include <utility>
#include "plotwidget.h"

#include "third_party/qcustomplot/qcustomplot.h"
#include "waveforminteraction.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>

AxisPlotWidget::AxisPlotWidget(QWidget *parent)
    : QWidget(parent)
    , m_plot(new QCustomPlot(this))
    , m_xTicker(new QCPAxisTickerFixed)
    , m_leftTicker(new QCPAxisTicker)
    , m_rightTicker(new QCPAxisTicker)
{
    WaveformUi::configurePlotRendering(m_plot);
    setMinimumHeight(72);
    setMinimumWidth(0);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_plot);

    m_plot->setBackground(QColor("#ffffff"));
    m_plot->setMinimumSize(1, 1);
    m_plot->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_plot->axisRect()->setBackground(QColor("#ffffff"));
    // The voltage axis can grow beyond the common minimum for longer ticks.
    m_plot->axisRect()->setAutoMargins(QCP::msTop | QCP::msBottom);
    auto minimumMargins = m_plot->axisRect()->minimumMargins();
    minimumMargins.setRight(PlotAreaRightMargin);
    m_plot->axisRect()->setMinimumMargins(minimumMargins);
    m_plot->axisRect()->setMargins(QMargins(PlotAreaLeftMargin,
                                            0,
                                            PlotAreaRightMargin,
                                            0));
    m_plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    m_plot->setNoAntialiasingOnDrag(true);
    m_plot->axisRect()->setRangeZoomFactor(0.5, 1.0 / 1.2);
    m_plot->xAxis->setTicker(m_xTicker);
    m_plot->yAxis->setTicker(m_leftTicker);
    m_plot->yAxis2->setTicker(m_rightTicker);
    m_leftTicker->setTickCount(4);
    m_leftTicker->setTickStepStrategy(QCPAxisTicker::tssReadability);
    m_rightTicker->setTickCount(4);
    m_rightTicker->setTickStepStrategy(QCPAxisTicker::tssReadability);
    connect(m_plot, &QCustomPlot::beforeReplot, this, [this]() {
        // Leave enough room between glyphs in compact three-plot layouts.
        const int tickCount = m_plot->height() < 112 ? 2 : 4;
        m_leftTicker->setTickCount(tickCount);
        m_rightTicker->setTickCount(tickCount);
    });
    for (QCPAxis *axis : {m_plot->yAxis, m_plot->yAxis2}) {
        axis->setNumberFormat(QStringLiteral("g"));
        axis->setNumberPrecision(6);
    }
    m_plot->xAxis->setLabel(QString());
    m_xTicker->setTickStep(0.1);
    m_xTicker->setScaleStrategy(QCPAxisTickerFixed::ssNone);
    m_plot->xAxis->setRange(0.0, 1.0);
    m_plot->yAxis->setRange(-1.0, 1.0);
    m_plot->yAxis2->setVisible(false);
    m_plot->legend->setVisible(false);
    m_plot->setAutoAddPlottableToLegend(false);

    for (QCPAxis *axis : {m_plot->xAxis, m_plot->yAxis, m_plot->yAxis2}) {
        WaveformUi::styleAxis(axis);
    }
    m_plot->installEventFilter(this);
    connect(m_plot->xAxis,
            qOverload<const QCPRange &>(&QCPAxis::rangeChanged),
            this,
            [this](const QCPRange &range) {
        if (!m_applyingTimeRange) {
            applyTimeRange(range.lower, range.upper);
        }
    });
    setZoomDirections(true, true);
}

void AxisPlotWidget::alignRightMarginWith(AxisPlotWidget *source)
{
    connect(source->m_plot, &QCustomPlot::afterLayout, this, [this, source] {
        const int right = source->m_plot->axisRect()->margins().right();
        auto margins = m_plot->axisRect()->margins();
        if (margins.right() == right)
            return;
        margins.setRight(right);
        m_plot->axisRect()->setMargins(margins);
        queueReplot();
    });
}

void AxisPlotWidget::setAxisInfo(const QString &title,
                                 const QString &unit,
                                 const QString &rightTitle,
                                 const QString &rightUnit)
{
    const QString leftLabel = unit.isEmpty() ? title.toLower()
                                             : QStringLiteral("%1 (%2)").arg(title.toLower(), unit);
    m_plot->yAxis->setLabel(leftLabel);
    m_physicalRight = m_hasRightAxis = !rightTitle.isEmpty();
    m_plot->yAxis2->setVisible(m_hasRightAxis);
    m_plot->axisRect()->setAutoMargins(QCP::msTop | QCP::msBottom |
                                       (m_hasRightAxis ? QCP::msRight : QCP::msNone));
    if (m_hasRightAxis) {
        m_plot->yAxis2->setTickLabelPadding(5);
        m_plot->yAxis2->setLabelPadding(5);
        m_plot->yAxis2->setPadding(4);
        m_plot->yAxis2->setLabel(rightUnit.isEmpty()
                                    ? rightTitle.toLower()
                                    : QStringLiteral("%1 (%2)").arg(rightTitle.toLower(), rightUnit));
    }
    setZoomDirections(m_horizontalZoomEnabled, m_verticalZoomEnabled);
}

void AxisPlotWidget::setDefaultRanges(double leftLower,
                                      double leftUpper,
                                      double leftTick,
                                      double rightLower,
                                      double rightUpper,
                                      double rightTick)
{
    m_leftDefaultLower = leftLower;
    m_leftDefaultUpper = leftUpper;
    m_leftDefaultTick = leftTick;
    m_rightDefaultLower = rightLower;
    m_rightDefaultUpper = rightUpper;
    m_rightDefaultTick = rightTick;
    m_plot->yAxis->setRange(leftLower, leftUpper);
    if (m_hasRightAxis) {
        m_plot->yAxis2->setRange(rightLower, rightUpper);
    }
}

void AxisPlotWidget::setAutoScaleMinimumTickScale(double leftScale, double rightScale)
{
    if (qIsFinite(leftScale) && leftScale > 0.0) {
        m_leftMinimumTickScale = leftScale;
    }
    if (qIsFinite(rightScale) && rightScale > 0.0) {
        m_rightMinimumTickScale = rightScale;
    } else {
        m_rightMinimumTickScale = m_leftMinimumTickScale;
    }
}

void AxisPlotWidget::setAvailableChannels(const QList<PlotChannel> &channels)
{
    m_availableChannels.clear();
    m_graphs.clear();
    m_plot->clearGraphs();
    for (const auto &channel : channels) addChannel(channel);
}

void AxisPlotWidget::addChannel(const PlotChannel &channel)
{
    m_availableChannels.append(channel);
    auto *graph = m_plot->addGraph(m_plot->xAxis, channel.rightAxis ? m_plot->yAxis2 : m_plot->yAxis);
    graph->setName(channel.label);
    graph->setPen(QPen(channel.color, 1.0));
    graph->setAdaptiveSampling(true);
    graph->setVisible(false);
    m_graphs.insert(channel.name, graph);
}

void AxisPlotWidget::updateChannelStyle(const PlotChannel &channel)
{
    auto *graph = m_graphs.value(channel.name);
    if (!graph) return;
    for (auto &entry : m_availableChannels) {
        if (entry.name != channel.name) continue;
        entry.label = channel.label;
        entry.color = channel.color;
        graph->setName(entry.label);
        QPen pen = graph->pen();
        pen.setColor(entry.color);
        graph->setPen(pen);
        queueReplot();
        break;
    }
}

void AxisPlotWidget::removeChannel(const QString &key)
{
    if (auto *graph = m_graphs.take(key)) m_plot->removeGraph(graph);
    for (int i = m_availableChannels.size()-1; i >= 0; --i)
        if (m_availableChannels[i].name == key) m_availableChannels.removeAt(i);
    m_enabledChannels.removeAll(key);
}

void AxisPlotWidget::setEnabledChannels(const QStringList &channels)
{
    m_hasRightAxis = m_physicalRight;
    for (const auto &ch : std::as_const(m_availableChannels))
        if (ch.rightAxis && channels.contains(ch.name)) m_hasRightAxis = true;
    m_plot->yAxis2->setVisible(m_hasRightAxis);
    m_enabledChannels = channels;
    for (auto it = m_graphs.cbegin(); it != m_graphs.cend(); ++it) {
        it.value()->setVisible(channels.contains(it.key()));
    }
    queueReplot();
}

QStringList AxisPlotWidget::enabledChannels() const
{
    return m_enabledChannels;
}

QVector<WaveformCsv::Sample> AxisPlotWidget::channelSnapshot(
    const QString &name, double minimumTime, double maximumTime) const
{
    QVector<WaveformCsv::Sample> result;
    const auto *graph = m_graphs.value(name, nullptr);
    if (!graph || maximumTime < minimumTime) return result;
    const auto data = graph->data();
    // QCustomPlot normally includes one neighbour on each side for line drawing.
    const auto first = data->findBegin(minimumTime, false);
    const auto end = data->findEnd(maximumTime, false);
    result.reserve(end - first);
    for (auto it = first; it != end; ++it) {
        if (qIsFinite(it->value)) result.append({it->key, it->value});
    }
    return result;
}

bool AxisPlotWidget::hasEnabledData() const
{
    for (const QString &name : m_enabledChannels) {
        const auto *graph = m_graphs.value(name, nullptr);
        if (graph && !graph->data()->isEmpty()) return true;
    }
    return false;
}

PlotAppendResult AxisPlotWidget::appendSamples(const QHash<QString, PlotSeriesBatch> &series)
{
    PlotAppendResult result;
    bool haveLeft = false;
    bool haveRight = false;
    double leftLower = 0.0;
    double leftUpper = 0.0;
    double rightLower = 0.0;
    double rightUpper = 0.0;

    for (const QString &name : m_enabledChannels) {
        QCPGraph *graph = m_graphs.value(name, nullptr);
        const auto seriesIt = series.constFind(name);
        if (!graph || seriesIt == series.cend() ||
            seriesIt->keys.isEmpty() || seriesIt->keys.size() != seriesIt->values.size()) {
            continue;
        }

        graph->addData(seriesIt->keys, seriesIt->values, true);
        double low = std::numeric_limits<double>::infinity(), high = -low;
        for (double v : seriesIt->values) {
            if (qIsFinite(v)) {
                low = qMin(low,v);
                high = qMax(high,v);
            }
        }
        if (low > high) continue;
        const bool rightAxis = graph->valueAxis() == m_plot->yAxis2;
        bool &haveValues = rightAxis ? haveRight : haveLeft;
        double &lower = rightAxis ? rightLower : leftLower;
        double &upper = rightAxis ? rightUpper : leftUpper;
        if (!haveValues) {
            lower = low;
            upper = high;
            haveValues = true;
        } else {
            lower = qMin(lower, low);
            upper = qMax(upper, high);
        }
    }

    if (haveLeft) {
        const QCPRange range = m_plot->yAxis->range();
        result.leftAxisClipped = WaveformInteraction::isVerticalRangeClipped(leftLower,
                                                                             leftUpper,
                                                                             range.lower,
                                                                             range.upper);
    }
    if (haveRight && m_hasRightAxis) {
        const QCPRange range = m_plot->yAxis2->range();
        result.rightAxisClipped = WaveformInteraction::isVerticalRangeClipped(rightLower,
                                                                              rightUpper,
                                                                              range.lower,
                                                                              range.upper);
    }
    return result;
}

void AxisPlotWidget::clearData()
{
    for (QCPGraph *graph : m_graphs) {
        graph->data()->clear();
    }
    m_xTicker->setTickStep(0.1);
    m_plot->xAxis->setRange(0.0, 1.0);
    m_plot->yAxis->setRange(m_leftDefaultLower, m_leftDefaultUpper);
    if (m_hasRightAxis) {
        m_plot->yAxis2->setRange(m_rightDefaultLower, m_rightDefaultUpper);
    }
    m_timeLower = 0.0;
    m_timeUpper = 1.0;
    m_latestTime = 0.0;
    queueReplot();
}

void AxisPlotWidget::trimBefore(double timeSeconds)
{
    for (QCPGraph *graph : m_graphs) {
        graph->data()->removeBefore(timeSeconds);
    }
}

void AxisPlotWidget::setTimeRange(double lower, double upper, bool notify)
{
    applyTimeRange(lower, upper, notify);
}

void AxisPlotWidget::setLatestTime(double latestTime)
{
    m_latestTime = qMax(0.0, latestTime);
}

void AxisPlotWidget::followLatest(double requestedSpan, bool notify)
{
    const WaveformInteraction::Range range =
        WaveformInteraction::followLatest(m_latestTime, requestedSpan);
    applyTimeRange(range.lower, range.upper, notify);
}

double AxisPlotWidget::timeSpan() const
{
    return qMax(0.0, m_timeUpper - m_timeLower);
}

void AxisPlotWidget::applyTimeRange(double lower, double upper, bool notify)
{
    if (!(upper > lower)) {
        upper = lower + 0.1;
    }
    const WaveformInteraction::Range bounded =
        WaveformInteraction::boundTimeRange(lower, upper, m_latestTime);
    m_timeLower = bounded.lower;
    m_timeUpper = bounded.upper;
    updateTimeTicker(m_timeLower, m_timeUpper);

    const QCPRange current = m_plot->xAxis->range();
    if (!qFuzzyCompare(current.lower + 1.0, m_timeLower + 1.0) ||
        !qFuzzyCompare(current.upper + 1.0, m_timeUpper + 1.0)) {
        m_applyingTimeRange = true;
        m_plot->xAxis->setRange(m_timeLower, m_timeUpper);
        m_applyingTimeRange = false;
    }
    if (notify) {
        emit timeRangeChanged(m_timeLower, m_timeUpper);
    }
}

void AxisPlotWidget::updateTimeTicker(double lower, double upper)
{
    const double span = qMax(0.001, upper - lower);
    const double tick = span >= 4.9 ? 1.0 : qMax(0.01, niceTick(span / 10.0));
    m_xTicker->setTickStep(tick);
    m_xTicker->setScaleStrategy(QCPAxisTickerFixed::ssNone);
}

void AxisPlotWidget::setAutoScaleEnabled(bool enabled)
{
    m_autoScaleEnabled = enabled;
}

void AxisPlotWidget::setZoomDirections(bool horizontal, bool vertical)
{
    m_horizontalZoomEnabled = horizontal;
    m_verticalZoomEnabled = vertical;

    Qt::Orientations directions;
    if (horizontal) {
        directions |= Qt::Horizontal;
    }
    if (vertical) {
        directions |= Qt::Vertical;
    }
    m_plot->axisRect()->setRangeZoom(directions);
    m_plot->axisRect()->setRangeDrag(directions);

    QList<QCPAxis *> horizontalAxes{m_plot->xAxis};
    QList<QCPAxis *> verticalAxes{m_plot->yAxis};
    if (m_hasRightAxis) {
        verticalAxes.append(m_plot->yAxis2);
    }
    m_plot->axisRect()->setRangeZoomAxes(horizontalAxes, verticalAxes);
    m_plot->axisRect()->setRangeDragAxes(horizontalAxes, verticalAxes);
}

double AxisPlotWidget::niceTick(double value)
{
    if (!(value > 0.0)) {
        return 1.0;
    }
    const double exponent = qFloor(qLn(value) / qLn(10.0));
    const double base = qPow(10.0, exponent);
    const double normalized = value / base;
    double step = 1.0;
    if (normalized > 5.0) {
        step = 10.0;
    } else if (normalized > 2.0) {
        step = 5.0;
    } else if (normalized > 1.0) {
        step = 2.0;
    }
    return step * base;
}

bool AxisPlotWidget::rescaleAxis(bool rightAxis, bool onlyIfNeeded, bool clippingOnly)
{
    bool foundAny = false;
    double dataLower = 0.0;
    double dataUpper = 0.0;

    for (const PlotChannel &channel : m_availableChannels) {
        if (channel.rightAxis != rightAxis || !m_enabledChannels.contains(channel.name)) {
            continue;
        }
        QCPGraph *graph = m_graphs.value(channel.name, nullptr);
        if (!graph) {
            continue;
        }
        bool found = false;
        const QCPRange range = graph->getValueRange(found, QCP::sdBoth, QCPRange(m_timeLower, m_timeUpper));
        if (!found) {
            continue;
        }
        if (!foundAny) {
            dataLower = range.lower;
            dataUpper = range.upper;
            foundAny = true;
        } else {
            dataLower = qMin(dataLower, range.lower);
            dataUpper = qMax(dataUpper, range.upper);
        }
    }

    if (!foundAny) {
        return false;
    }

    QCPAxis *axis = rightAxis ? m_plot->yAxis2 : m_plot->yAxis;
    const double fallbackTick = rightAxis ? m_rightDefaultTick : m_leftDefaultTick;
    const double minimumTickScale = rightAxis ? m_rightMinimumTickScale
                                               : m_leftMinimumTickScale;
    const QCPRange current = axis->range();
    if (onlyIfNeeded) {
        const bool needsRescale = clippingOnly
            ? WaveformInteraction::isVerticalRangeClipped(dataLower,
                                                          dataUpper,
                                                          current.lower,
                                                          current.upper)
            : WaveformInteraction::needsVerticalRescale(dataLower,
                                                        dataUpper,
                                                        current.lower,
                                                        current.upper,
                                                        fallbackTick,
                                                        minimumTickScale);
        if (!needsRescale) {
            return false;
        }
    }

    const WaveformInteraction::Range target =
        WaveformInteraction::targetVerticalRange(dataLower,
                                                 dataUpper,
                                                 fallbackTick,
                                                 minimumTickScale);
    axis->setRange(target.lower, target.upper);
    return true;
}

void AxisPlotWidget::rescaleVisible()
{
    if (!m_autoScaleEnabled) {
        return;
    }
    rescaleAxis(false, false);
    if (m_hasRightAxis) {
        rescaleAxis(true, false);
    }
}

bool AxisPlotWidget::rescaleVisibleIfNeeded()
{
    if (!m_autoScaleEnabled) {
        return false;
    }
    bool changed = rescaleAxis(false, true);
    if (m_hasRightAxis) {
        changed = rescaleAxis(true, true) || changed;
    }
    return changed;
}

bool AxisPlotWidget::expandVisibleIfClipped(bool leftAxisClipped, bool rightAxisClipped)
{
    if (!m_autoScaleEnabled) {
        return false;
    }
    bool changed = leftAxisClipped && rescaleAxis(false, true, true);
    if (m_hasRightAxis && rightAxisClipped) {
        changed = rescaleAxis(true, true, true) || changed;
    }
    return changed;
}

void AxisPlotWidget::queueReplot()
{
    if (isVisible()) {
        m_plot->replot(QCustomPlot::rpQueuedReplot);
    }
}

bool AxisPlotWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_plot) {
        return QWidget::eventFilter(watched, event);
    }

    if (event->type() == QEvent::Wheel) {
        emit userInteractionStarted();
        QTimer::singleShot(0, this, [this]() {
            emit userInteractionFinished(timeSpan());
        });
    } else if (event->type() == QEvent::MouseButtonPress) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            m_dragInteractionActive = true;
            emit userInteractionStarted();
        }
    } else if (event->type() == QEvent::MouseButtonRelease && m_dragInteractionActive) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            m_dragInteractionActive = false;
            QTimer::singleShot(0, this, [this]() {
                emit userInteractionFinished(timeSpan());
            });
        }
    }
    return QWidget::eventFilter(watched, event);
}

WaveTemperatureBar::WaveTemperatureBar(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(34);
    setMaximumHeight(38);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void WaveTemperatureBar::setTemperature(double value)
{
    m_temperature = qBound(-10.0, value, 150.0);
    update();
}

void WaveTemperatureBar::setAvailable(bool available)
{
    m_available = available;
    update();
}

void WaveTemperatureBar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = rect().adjusted(1.0, 4.0, -1.0, -4.0);
    const double bulbSize = qMin(bounds.height(), 28.0);
    const QRectF bulb(bounds.right() - bulbSize, bounds.center().y() - bulbSize / 2.0, bulbSize, bulbSize);
    const QRectF tube(bounds.left() + 8.0,
                      bounds.center().y() - 5.0,
                      qMax(10.0, bulb.left() - bounds.left() - 10.0),
                      10.0);

    painter.setPen(QPen(QColor("#9aa7b8"), 1.2));
    painter.setBrush(QColor("#ffffff"));
    painter.drawRoundedRect(tube, 5.0, 5.0);
    painter.drawEllipse(bulb);

    if (m_available) {
        const double ratio = qBound(0.0, (m_temperature + 10.0) / 160.0, 1.0);
        QRectF mercury = tube.adjusted(2.0, 2.0, -2.0, -2.0);
        mercury.setWidth(mercury.width() * ratio);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#ef4444"));
        painter.drawRoundedRect(mercury, 3.0, 3.0);
        painter.drawEllipse(bulb.adjusted(4.0, 4.0, -4.0, -4.0));
    }

    painter.setPen(QColor("#4b5563"));
    QFont valueFont = font();
    valueFont.setPixelSize(12);
    valueFont.setBold(true);
    painter.setFont(valueFont);
    const QString text = m_available
        ? QString::number(m_temperature, 'f', 1) + QStringLiteral(" \u2103")
        : QStringLiteral("--.- \u2103");
    painter.drawText(bounds, Qt::AlignCenter, text);
}

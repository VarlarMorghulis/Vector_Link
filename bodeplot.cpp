#include "bodeplot.h"

#include "sweepplan.h"
#include "third_party/qcustomplot/qcustomplot.h"
#include "waveformuistyle.h"

#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QToolButton>
#include <QSignalBlocker>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
const QColor MagnitudeColor("#2563eb");
const QColor PhaseColor("#d97706");
const QColor MarkerColor("#dc2626");
constexpr int AxisLeftMargin = WaveformUi::PlotLeftMargin;
constexpr int AxisRightMargin = WaveformUi::PlotRightMargin;

void stylePlot(QCustomPlot *plot, const QString &yLabel, bool showXAxis)
{
    WaveformUi::configurePlotRendering(plot);
    plot->setBackground(Qt::white);
    plot->axisRect()->setBackground(Qt::white);
    // Identical fixed side margins keep frequency coordinates aligned even
    // when the magnitude and phase tick labels have different widths.
    plot->axisRect()->setAutoMargins(QCP::msTop | QCP::msBottom);
    plot->axisRect()->setMargins(QMargins(AxisLeftMargin, 5, AxisRightMargin, showXAxis ? 34 : 8));
    plot->setNoAntialiasingOnDrag(true);
    plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);
    plot->xAxis->setScaleType(QCPAxis::stLogarithmic);
    plot->xAxis->setLabel(showXAxis ? QStringLiteral("Frequency (Hz)") : QString());
    plot->yAxis->setLabel(yLabel);
    for (QCPAxis *axis : {plot->xAxis, plot->yAxis, plot->xAxis2, plot->yAxis2}) {
        WaveformUi::styleAxis(axis);
    }
    // Secondary axes provide the top/right edges without duplicate labels,
    // ticks or grid lines on top of the primary axes.
    for (QCPAxis *axis : {plot->xAxis2, plot->yAxis2}) {
        axis->setVisible(true);
        axis->setTicks(false);
        axis->setTickLabels(false);
        axis->setLabel(QString());
        axis->grid()->setVisible(false);
    }
}

QCPItemStraightLine *makeLine(QCustomPlot *plot, const QPen &pen)
{
    auto *line = new QCPItemStraightLine(plot);
    line->setPen(pen);
    line->setClipToAxisRect(true);
    line->setClipAxisRect(plot->axisRect());
    return line;
}

QCPItemText *makeText(QCustomPlot *plot, const QColor &color)
{
    auto *text = new QCPItemText(plot);
    text->setColor(color);
    text->setFont(QFont(plot->font().family(), 9));
    text->setPositionAlignment(Qt::AlignLeft | Qt::AlignTop);
    text->setClipToAxisRect(true);
    text->setClipAxisRect(plot->axisRect());
    return text;
}
}

BodePlotWidget::BodePlotWidget(QWidget *parent)
    : QWidget(parent)
    , m_magnitudePlot(new QCustomPlot(this))
    , m_phasePlot(new QCustomPlot(this))
    , m_xTicker(new QCPAxisTickerLog)
{
    setMinimumHeight(240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);
    auto *toolbar = new QWidget(this);
    toolbar->setFixedHeight(26);
    auto *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(0, 1, 0, 1);
    toolbarLayout->setSpacing(0);
    m_exportButton = WaveformUi::makeButton(toolbar, QStringLiteral(":/save.png"),
                                           QStringLiteral("数据保存（CSV）"));
    m_exportButton->setObjectName(QStringLiteral("bodeSaveButton"));
    m_exportButton->setEnabled(false);
    connect(m_exportButton, &QToolButton::clicked, this, &BodePlotWidget::exportRequested);
    toolbarLayout->addWidget(m_exportButton);
    toolbarLayout->addStretch();
    root->addWidget(toolbar);

    // The border belongs only to the plots; the cursor toolbar is its sibling.
    auto *plotFrame = new QFrame(this);
    plotFrame->setObjectName(QStringLiteral("bodePlotFrame"));
    plotFrame->setStyleSheet(QStringLiteral(
        "QFrame#bodePlotFrame { background:#ffffff; border:1px solid #d6dee9; border-radius:7px; }"));
    auto *plotsLayout = new QGridLayout(plotFrame);
    plotsLayout->setContentsMargins(1, 1, 1, 1);
    plotsLayout->setSpacing(1);
    plotsLayout->addWidget(m_magnitudePlot, 0, 0);
    plotsLayout->addWidget(m_phasePlot, 1, 0);
    root->addWidget(plotFrame, 1);

    stylePlot(m_magnitudePlot, QStringLiteral("dB"), false);
    stylePlot(m_phasePlot, QStringLiteral("degree"), true);
    m_xTicker->setLogBase(10.0);
    m_xTicker->setSubTickCount(8);
    m_magnitudePlot->xAxis->setTicker(m_xTicker);
    m_phasePlot->xAxis->setTicker(m_xTicker);

    m_magnitudeGraph = m_magnitudePlot->addGraph();
    m_magnitudeGraph->setPen(QPen(MagnitudeColor, 1.6));
    m_magnitudeGraph->setLineStyle(QCPGraph::lsLine);
    m_magnitudeGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, 3));
    m_magnitudeGraph->setName(QStringLiteral("Magnitude"));
    m_phaseGraph = m_phasePlot->addGraph();
    m_phaseGraph->setPen(QPen(PhaseColor, 1.6));
    m_phaseGraph->setLineStyle(QCPGraph::lsLine);
    m_phaseGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, 3));
    m_phaseGraph->setName(QStringLiteral("Phase"));

    for (QCustomPlot *plot : {m_magnitudePlot, m_phasePlot}) {
        plot->legend->setVisible(true);
        plot->legend->setBrush(Qt::NoBrush);
        plot->legend->setBorderPen(Qt::NoPen);
        plot->legend->setSelectedBrush(Qt::NoBrush);
        plot->legend->setSelectedBorderPen(Qt::NoPen);
        plot->legend->setSelectableParts(QCPLegend::spNone);
        plot->legend->setFont(QFont(plot->legend->font().family(), 9));
        // Reserve a row above each coordinate area instead of overlaying it.
        plot->axisRect()->insetLayout()->take(plot->legend);
        auto *legendRow = new QCPLayoutInset;
        legendRow->setMargins(QMargins(AxisLeftMargin, 0, AxisRightMargin, 0));
        legendRow->setMinimumSize(0, 26);
        legendRow->setMaximumSize(QWIDGETSIZE_MAX, 26);
        legendRow->addElement(plot->legend, Qt::AlignRight | Qt::AlignVCenter);
        plot->plotLayout()->insertRow(0);
        plot->plotLayout()->addElement(0, 0, legendRow);
        plot->plotLayout()->setRowSpacing(0);
        plot->installEventFilter(this);
    }

    m_minus3dBDbLine = makeLine(m_magnitudePlot, QPen(MarkerColor, 1.0, Qt::DashLine));
    m_minus3dBFreqLine = makeLine(m_magnitudePlot, QPen(MarkerColor, 1.0, Qt::DashLine));
    m_minus3dBCaption = makeText(m_magnitudePlot, MarkerColor);
    m_minus3dBCaption->setPositionAlignment(Qt::AlignLeft | Qt::AlignBottom);
    m_cursorMagnitudeLine = makeLine(m_magnitudePlot, QPen(QColor("#111827"), 1.0, Qt::DashLine));
    m_cursorPhaseLine = makeLine(m_phasePlot, QPen(QColor("#111827"), 1.0, Qt::DashLine));
    m_cursorMagnitudeText = makeText(m_magnitudePlot, QColor("#111827"));
    m_cursorPhaseText = makeText(m_phasePlot, QColor("#111827"));

    m_cursorButton = WaveformUi::makeButton(toolbar, QStringLiteral(":/cursor.png"),
                                           QStringLiteral("显示/隐藏游标"), true);
    m_cursorButton->setObjectName(QStringLiteral("bodeCursorButton"));
    toolbarLayout->addWidget(m_cursorButton);
    const auto setCursorAppearance = [this](bool enabled) {
        const QColor color = enabled ? QColor("#f2c94c") : QColor("#2d2d2d");
        const QPen cursorPen(color, enabled ? 1.2 : 1.0, Qt::DashLine);
        m_cursorMagnitudeLine->setPen(cursorPen);
        m_cursorPhaseLine->setPen(cursorPen);
        m_cursorButton->setIcon(WaveformUi::icon(QStringLiteral(":/cursor.png"), color));
    };
    setCursorAppearance(false);
    connect(m_cursorButton, &QToolButton::toggled, this, [this, setCursorAppearance](bool enabled) {
        m_cursorVisible = enabled;
        m_cursorDragging = false;
        setCursorAppearance(enabled);
        if (enabled) {
            const QCPRange range = m_magnitudePlot->xAxis->range();
            if (m_cursorFrequencyHz <= range.lower || m_cursorFrequencyHz >= range.upper) {
                m_cursorFrequencyHz = std::sqrt(range.lower * range.upper);
            }
            setCursorFrequency(m_cursorFrequencyHz);
        }
        updateCursorItems();
        m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
        m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
    });

    m_magnitudePlot->xAxis->setRange(1.0, 1000.0);
    m_phasePlot->xAxis->setRange(1.0, 1000.0);
    m_magnitudePlot->yAxis->setRange(-30.0, 10.0);
    m_phasePlot->yAxis->setRange(-180.0, 90.0);
    // Share ranges, not just tickers: a ticker only controls tick formatting.
    for (QCustomPlot *source : {m_magnitudePlot, m_phasePlot}) {
        QCustomPlot *target = source == m_magnitudePlot ? m_phasePlot : m_magnitudePlot;
        connect(source->xAxis, qOverload<const QCPRange &>(&QCPAxis::rangeChanged),
                this, [this, source, target](const QCPRange &range) {
            const QSignalBlocker blocker(target->xAxis);
            target->xAxis->setRange(range);
            updateCursorItems();
            source->replot(QCustomPlot::rpQueuedReplot);
            target->replot(QCustomPlot::rpQueuedReplot);
        });
    }
    setMarkerVisible(false);
    updateCursorItems();
    m_initialized = true;
}

bool BodePlotWidget::eventFilter(QObject *watched, QEvent *event)
{
    auto *plot = qobject_cast<QCustomPlot *>(watched);
    if (!plot) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::Wheel ||
        (event->type() == QEvent::MouseButtonPress && !m_cursorVisible)) {
        m_userAdjustedRanges = true;
    }
    if (!m_cursorVisible) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && plot->axisRect()->rect().contains(mouse->pos())) {
            m_cursorDragging = true;
            updateCursorFromPlot(plot, mouse->pos());
            return true;
        }
    } else if (event->type() == QEvent::MouseMove && m_cursorDragging) {
        updateCursorFromPlot(plot, static_cast<QMouseEvent *>(event)->pos());
        return true;
    } else if (event->type() == QEvent::MouseButtonRelease) {
        m_cursorDragging = false;
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void BodePlotWidget::setPlan(double fStartHz, double fEndHz)
{
    if (fStartHz > 0.0 && fEndHz > fStartHz) {
        m_fStartHz = fStartHz;
        m_fEndHz = fEndHz;
        m_hasPlan = true;
        m_cursorFrequencyHz = qBound(m_fStartHz, m_cursorFrequencyHz, m_fEndHz);
    }
}

void BodePlotWidget::beginSweep()
{
    m_frequencies.clear();
    m_gainsDb.clear();
    m_phasesDeg.clear();
    m_userAdjustedRanges = false;
    setMarkerVisible(false);
    applyDataToGraphs();
    updateRanges();
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

void BodePlotWidget::addPoint(double freqHz, double gainDb, double phaseDeg)
{
    if (freqHz <= 0.0) {
        return;
    }
    m_frequencies.append(freqHz);
    m_gainsDb.append(gainDb);
    m_phasesDeg.append(phaseDeg);
    applyDataToGraphs();
    if (!m_userAdjustedRanges) {
        updateRanges();
    }
    updateMarker();
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

void BodePlotWidget::finishSweep()
{
    updateMarker();
    if (!m_userAdjustedRanges) {
        updateRanges();
    }
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

void BodePlotWidget::clearData()
{
    m_frequencies.clear();
    m_gainsDb.clear();
    m_phasesDeg.clear();
    m_userAdjustedRanges = false;
    setMarkerVisible(false);
    applyDataToGraphs();
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

QVector<double> BodePlotWidget::smoothSeries(const QVector<double> &x, const QVector<double> &y)
{
    Q_UNUSED(x)
    if (y.size() < 3) {
        return y;
    }
    constexpr int segments = 8;
    QVector<double> result;
    result.reserve((y.size() - 1) * segments + 1);
    for (int i = 0; i < y.size() - 1; ++i) {
        const double p0 = y.at(qMax(0, i - 1));
        const double p1 = y.at(i);
        const double p2 = y.at(i + 1);
        const double p3 = y.at(qMin(y.size() - 1, i + 2));
        for (int s = 0; s < segments; ++s) {
            const double t = double(s) / segments;
            const double t2 = t * t;
            const double t3 = t2 * t;
            result.append(0.5 * ((2.0 * p1) + (-p0 + p2) * t +
                                 (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                                 (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3));
        }
    }
    result.append(y.last());
    return result;
}

void BodePlotWidget::applyDataToGraphs()
{
    if (m_frequencies.isEmpty()) {
        m_magnitudeGraph->data()->clear();
        m_phaseGraph->data()->clear();
        return;
    }
    QVector<double> x;
    QVector<double> gains;
    QVector<double> phases;
    if (m_frequencies.size() >= 3) {
        constexpr int segments = 8;
        x.reserve((m_frequencies.size() - 1) * segments + 1);
        for (int i = 0; i < m_frequencies.size() - 1; ++i) {
            const double logStart = std::log(m_frequencies.at(i));
            const double logEnd = std::log(m_frequencies.at(i + 1));
            for (int s = 0; s < segments; ++s) {
                const double t = double(s) / segments;
                x.append(std::exp(logStart + (logEnd - logStart) * t));
            }
        }
        x.append(m_frequencies.last());
        gains = smoothSeries(m_frequencies, m_gainsDb);
        phases = smoothSeries(m_frequencies, m_phasesDeg);
    } else {
        x = m_frequencies;
        gains = m_gainsDb;
        phases = m_phasesDeg;
    }
    m_magnitudeGraph->setData(x, gains, true);
    m_phaseGraph->setData(x, phases, true);
}

void BodePlotWidget::updateRanges()
{
    const double lower = m_hasPlan ? m_fStartHz : (m_frequencies.isEmpty() ? 1.0 : m_frequencies.first());
    const double upper = m_hasPlan ? m_fEndHz : (m_frequencies.isEmpty() ? 1000.0 : m_frequencies.last());
    m_magnitudePlot->xAxis->setRange(lower, upper);
    m_phasePlot->xAxis->setRange(lower, upper);
    if (m_gainsDb.isEmpty()) {
        return;
    }
    auto rangeFor = [](const QVector<double> &values, double minSpan) {
        double minimum = *std::min_element(values.cbegin(), values.cend());
        double maximum = *std::max_element(values.cbegin(), values.cend());
        double span = maximum - minimum;
        if (span < minSpan) {
            const double center = 0.5 * (minimum + maximum);
            minimum = center - minSpan / 2.0;
            maximum = center + minSpan / 2.0;
            span = minSpan;
        }
        return QCPRange(minimum - 0.10 * span, maximum + 0.10 * span);
    };
    m_magnitudePlot->yAxis->setRange(rangeFor(m_gainsDb, 6.0));
    m_phasePlot->yAxis->setRange(rangeFor(m_phasesDeg, 30.0));
}

void BodePlotWidget::updateMarker()
{
    double fc = 0.0;
    if (!SweepPlan::findMinus3dBFrequency(m_frequencies, m_gainsDb, &fc)) {
        setMarkerVisible(false);
        return;
    }
    const double targetDb = m_gainsDb.first() - 3.0;
    const double xLower = m_hasPlan ? m_fStartHz : m_frequencies.first();
    const double xUpper = m_hasPlan ? m_fEndHz : m_frequencies.last();
    m_minus3dBDbLine->point1->setCoords(xLower, targetDb);
    m_minus3dBDbLine->point2->setCoords(xUpper, targetDb);
    m_minus3dBFreqLine->point1->setCoords(fc, m_magnitudePlot->yAxis->range().lower - 1000.0);
    m_minus3dBFreqLine->point2->setCoords(fc, m_magnitudePlot->yAxis->range().upper + 1000.0);
    m_minus3dBCaption->position->setCoords(fc, targetDb);
    m_minus3dBCaption->setText(QStringLiteral(" -3dB: %1 Hz").arg(fc, 0, 'f', fc < 100.0 ? 2 : 1));
    setMarkerVisible(true);
}

void BodePlotWidget::setMarkerVisible(bool visible)
{
    m_minus3dBDbLine->setVisible(visible);
    m_minus3dBFreqLine->setVisible(visible);
    m_minus3dBCaption->setVisible(visible);
}

void BodePlotWidget::setCursorFrequency(double frequencyHz)
{
    const QCPRange range = m_magnitudePlot->xAxis->range();
    m_cursorFrequencyHz = qBound(range.lower, frequencyHz, range.upper);
    updateCursorItems();
}

void BodePlotWidget::updateCursorItems()
{
    const bool lineVisible = m_cursorVisible;
    const double frequency = m_cursorFrequencyHz;
    const bool valueVisible = lineVisible && !m_frequencies.isEmpty() &&
                              frequency >= m_frequencies.first() && frequency <= m_frequencies.last();
    m_cursorMagnitudeLine->setVisible(lineVisible);
    m_cursorPhaseLine->setVisible(lineVisible);
    m_cursorMagnitudeText->setVisible(valueVisible);
    m_cursorPhaseText->setVisible(valueVisible);
    if (!lineVisible) {
        return;
    }
    m_cursorMagnitudeLine->point1->setCoords(frequency, m_magnitudePlot->yAxis->range().lower - 1000.0);
    m_cursorMagnitudeLine->point2->setCoords(frequency, m_magnitudePlot->yAxis->range().upper + 1000.0);
    m_cursorPhaseLine->point1->setCoords(frequency, m_phasePlot->yAxis->range().lower - 1000.0);
    m_cursorPhaseLine->point2->setCoords(frequency, m_phasePlot->yAxis->range().upper + 1000.0);
    if (!valueVisible) {
        return;
    }
    // Interpolate the displayed (smoothed) graph in log-frequency coordinates,
    // so both readouts describe the curve at the shared cursor position.
    const auto valueAtCursor = [frequency](QCPGraph *graph) {
        const auto data = graph->data();
        const auto right = data->findBegin(frequency, false);
        if (right == data->constBegin()) {
            return right->value;
        }
        if (right == data->constEnd()) {
            return (right - 1)->value;
        }
        const auto left = right - 1;
        const double span = std::log(right->key / left->key);
        const double fraction = span > 0.0 ? std::log(frequency / left->key) / span : 0.0;
        return left->value + fraction * (right->value - left->value);
    };
    m_cursorMagnitudeText->position->setCoords(frequency, m_magnitudePlot->yAxis->range().upper);
    m_cursorPhaseText->position->setCoords(frequency, m_phasePlot->yAxis->range().upper);
    m_cursorMagnitudeText->setText(QStringLiteral("%1 Hz  %2 dB").arg(frequency, 0, 'g', 5).arg(valueAtCursor(m_magnitudeGraph), 0, 'f', 2));
    m_cursorPhaseText->setText(QStringLiteral("%1 Hz  %2 degree").arg(frequency, 0, 'g', 5).arg(valueAtCursor(m_phaseGraph), 0, 'f', 1));
}

void BodePlotWidget::updateCursorFromPlot(QCustomPlot *plot, const QPoint &position)
{
    const QRect rect = plot->axisRect()->rect();
    setCursorFrequency(plot->xAxis->pixelToCoord(qBound(rect.left(), position.x(), rect.right())));
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

bool BodePlotWidget::minus3dBFrequency(double *fcHz) const
{
    return SweepPlan::findMinus3dBFrequency(m_frequencies, m_gainsDb, fcHz);
}

bool BodePlotWidget::exportCsv(const QString &path) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    QTextStream stream(&file);
    stream << SweepPlan::csvHeader();
    for (int i = 0; i < m_frequencies.size(); ++i) {
        stream << SweepPlan::csvRow(m_frequencies.at(i), m_gainsDb.at(i), m_phasesDeg.at(i));
    }
    return true;
}

void BodePlotWidget::setExportEnabled(bool enabled)
{
    m_exportButton->setEnabled(enabled);
}

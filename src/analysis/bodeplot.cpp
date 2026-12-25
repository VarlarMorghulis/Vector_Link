#include "bodeplot.h"

#include "sweepplan.h"
#include "third_party/qcustomplot/qcustomplot.h"
#include "waveformuistyle.h"

#include <QAbstractButton>
#include <QEasingCurve>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QTextStream>
#include <QToolButton>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
const QColor MagnitudeColor("#2563eb");
const QColor PhaseColor("#d97706");
const QColor MarkerColor("#dc2626");
constexpr int AxisLeftMargin = WaveformUi::PlotLeftMargin;
constexpr int AxisRightMargin = WaveformUi::PlotRightMargin;

class BodeLoopModeToggle final : public QAbstractButton
{
public:
    explicit BodeLoopModeToggle(QWidget *parent = nullptr)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setChecked(false);
        setFixedSize(106, 22);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(QStringLiteral("切换开环 / 闭环"));

        m_animation = new QVariantAnimation(this);
        m_animation->setDuration(180);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_position = value.toReal();
            update();
        });
        connect(this, &QAbstractButton::toggled, this, [this](bool openLoop) {
            m_animation->stop();
            m_animation->setStartValue(m_position);
            m_animation->setEndValue(openLoop ? 1.0 : 0.0);
            m_animation->start();
        });
    }

    QSize sizeHint() const override
    {
        return QSize(106, 22);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const qreal pos = qBound(0.0, m_position, 1.0);
        const QColor dark("#111827");
        const QColor light("#ffffff");
        const QColor bgColor = QColor::fromRgbF(
            dark.redF() + (light.redF() - dark.redF()) * pos,
            dark.greenF() + (light.greenF() - dark.greenF()) * pos,
            dark.blueF() + (light.blueF() - dark.blueF()) * pos);
        const QColor fgColor = QColor::fromRgbF(
            light.redF() + (dark.redF() - light.redF()) * pos,
            light.greenF() + (dark.greenF() - light.greenF()) * pos,
            light.blueF() + (dark.blueF() - light.blueF()) * pos);

        const QRectF pillRect(0.6, 0.6, width() - 1.2, height() - 1.2);
        const qreal radius = pillRect.height() * 0.5;
        painter.setPen(QPen(dark, 1.2));
        painter.setBrush(bgColor);
        painter.drawRoundedRect(pillRect, radius, radius);

        const qreal thumbSize = 16.0;
        const qreal margin = 3.0;
        const qreal thumbTravel = width() - 2.0 * margin - thumbSize;
        const QRectF thumbRect(margin + thumbTravel * pos,
                               (height() - thumbSize) * 0.5,
                               thumbSize,
                               thumbSize);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fgColor);
        painter.drawEllipse(thumbRect);

        QFont labelFont = font();
        labelFont.setPointSizeF(8.5);
        labelFont.setWeight(QFont::DemiBold);
        painter.setFont(labelFont);
        painter.setPen(fgColor);

        const bool showOpen = isChecked();
        const QString label = showOpen ? QStringLiteral("Open Loop") : QStringLiteral("Close Loop");
        const QRectF textRect = showOpen
                                    ? QRectF(6.0, 0.0, width() - thumbSize - 11.0, height())
                                    : QRectF(margin + thumbSize + 2.0, 0.0, width() - thumbSize - 11.0, height());
        painter.drawText(textRect, Qt::AlignCenter, label);
    }

private:
    QVariantAnimation *m_animation = nullptr;
    qreal m_position = 0.0;
};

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

QCPItemTracer *makeCursorRing(QCustomPlot *plot, const QColor &color)
{
    auto *ring = new QCPItemTracer(plot);
    ring->setStyle(QCPItemTracer::tsCircle);
    ring->setSize(8);
    ring->setPen(QPen(color, 1.8));
    ring->setBrush(Qt::white);
    ring->setSelectable(false);
    return ring;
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
} // namespace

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

    auto *loopToggle = new BodeLoopModeToggle(toolbar);
    loopToggle->setObjectName(QStringLiteral("bodeLoopModeToggle"));
    m_loopModeToggle = loopToggle;
    connect(m_loopModeToggle, &QAbstractButton::toggled, this, [this](bool openLoop) {
        setOpenLoopMode(openLoop);
    });
    toolbarLayout->addWidget(m_loopModeToggle, 0, Qt::AlignVCenter);
    toolbarLayout->addSpacing(8);

    m_exportButton = WaveformUi::makeButton(toolbar, QStringLiteral(":/save.png"),
                                            QStringLiteral("导出 CSV"));
    m_exportButton->setObjectName(QStringLiteral("bodeSaveButton"));
    m_exportButton->setEnabled(false);
    connect(m_exportButton, &QToolButton::clicked, this, &BodePlotWidget::exportRequested);
    toolbarLayout->addWidget(m_exportButton);
    toolbarLayout->addStretch();
    auto *fitButton = WaveformUi::makeButton(toolbar, QStringLiteral(":/wave_auto_scale.png"),
                                            QStringLiteral("自动适配伯德图"));
    fitButton->setObjectName(QStringLiteral("bodeAutoScaleButton"));
    fitButton->setAccessibleName(fitButton->toolTip());
    toolbarLayout->addWidget(fitButton);
    toolbarLayout->addSpacing(4);
    connect(fitButton, &QToolButton::clicked, this, [this] {
        m_userAdjustedRanges = false;
        updateRanges();
        updateMarker();
        const auto range = m_magnitudePlot->xAxis->range();
        if (m_cursorVisible && !range.contains(m_cursorFrequencyHz))
            m_cursorFrequencyHz = std::sqrt(range.lower * range.upper);
        updateCursorItems();
        m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
        m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
    });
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
    m_magnitudeGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssNone));
    m_magnitudeGraph->setName(QStringLiteral("Magnitude"));

    m_magnitudePointsGraph = m_magnitudePlot->addGraph();
    m_magnitudePointsGraph->setPen(Qt::NoPen);
    m_magnitudePointsGraph->setLineStyle(QCPGraph::lsNone);
    m_magnitudePointsGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, MagnitudeColor, MagnitudeColor, 3.5));
    m_magnitudePointsGraph->removeFromLegend();

    m_magnitudeSatGraph = m_magnitudePlot->addGraph();
    m_magnitudeSatGraph->setPen(Qt::NoPen);
    m_magnitudeSatGraph->setLineStyle(QCPGraph::lsNone);
    m_magnitudeSatGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, QPen(MarkerColor, 1.5), Qt::NoBrush, 7.0));
    m_magnitudeSatGraph->removeFromLegend();

    m_phaseGraph = m_phasePlot->addGraph();
    m_phaseGraph->setPen(QPen(PhaseColor, 1.6));
    m_phaseGraph->setLineStyle(QCPGraph::lsLine);
    m_phaseGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssNone));
    m_phaseGraph->setName(QStringLiteral("Phase"));

    m_phasePointsGraph = m_phasePlot->addGraph();
    m_phasePointsGraph->setPen(Qt::NoPen);
    m_phasePointsGraph->setLineStyle(QCPGraph::lsNone);
    m_phasePointsGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssDisc, PhaseColor, PhaseColor, 3.5));
    m_phasePointsGraph->removeFromLegend();

    m_phaseSatGraph = m_phasePlot->addGraph();
    m_phaseSatGraph->setPen(Qt::NoPen);
    m_phaseSatGraph->setLineStyle(QCPGraph::lsNone);
    m_phaseSatGraph->setScatterStyle(QCPScatterStyle(QCPScatterStyle::ssCircle, QPen(MarkerColor, 1.5), Qt::NoBrush, 7.0));
    m_phaseSatGraph->removeFromLegend();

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

    m_zeroDbLine = makeLine(m_magnitudePlot, QPen(MarkerColor, 1.0, Qt::DashLine));
    m_crossoverFreqLine = makeLine(m_magnitudePlot, QPen(MarkerColor, 1.0, Qt::DashLine));
    m_crossoverCaption = makeText(m_magnitudePlot, MarkerColor);
    m_crossoverCaption->setPositionAlignment(Qt::AlignLeft | Qt::AlignBottom);

    m_minus180DegLine = makeLine(m_phasePlot, QPen(MarkerColor, 1.0, Qt::DashLine));
    m_pmFreqLine = makeLine(m_phasePlot, QPen(MarkerColor, 1.0, Qt::DashLine));
    m_pmCaption = makeText(m_phasePlot, MarkerColor);
    m_pmCaption->setPositionAlignment(Qt::AlignLeft | Qt::AlignBottom);

    m_cursorMagnitudeLine = makeLine(m_magnitudePlot, QPen(QColor("#111827"), 1.0, Qt::DashLine));
    m_cursorPhaseLine = makeLine(m_phasePlot, QPen(QColor("#111827"), 1.0, Qt::DashLine));
    m_cursorMagnitudeRing = makeCursorRing(m_magnitudePlot, MagnitudeColor);
    m_cursorPhaseRing = makeCursorRing(m_phasePlot, PhaseColor);
    m_cursorMagnitudeText = makeText(m_magnitudePlot, QColor("#111827"));
    m_cursorPhaseText = makeText(m_phasePlot, QColor("#111827"));
    for (auto *text : {m_cursorMagnitudeText, m_cursorPhaseText})
        text->setPadding(QMargins(6, 0, 6, 0));

    m_cursorButton = WaveformUi::makeButton(toolbar, QStringLiteral(":/cursor.png"),
                                            QStringLiteral("切换游标"), true);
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

    updateRanges();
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
    setClosedMarkerVisible(false);
    setOpenMarkerVisible(false);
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
    m_openGainsDb.clear();
    m_openPhasesDeg.clear();
    m_satFlags.clear();
    m_sweepFinished = false;
    m_userAdjustedRanges = false;
    setClosedMarkerVisible(false);
    setOpenMarkerVisible(false);
    applyDataToGraphs();
    updateRanges();
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

void BodePlotWidget::addPoint(double freqHz, double gainDb, double phaseDeg, quint8 satFlags)
{
    if (freqHz <= 0.0) {
        return;
    }

    double unwrappedPhase = phaseDeg;
    if (!m_phasesDeg.isEmpty()) {
        double diff = unwrappedPhase - m_phasesDeg.last();
        while (diff > 180.0) {
            unwrappedPhase -= 360.0;
            diff -= 360.0;
        }
        while (diff < -180.0) {
            unwrappedPhase += 360.0;
            diff += 360.0;
        }
    }

    m_frequencies.append(freqHz);
    m_gainsDb.append(gainDb);
    m_phasesDeg.append(unwrappedPhase);
    m_satFlags.append(satFlags);
    SweepPlan::closedToOpenLoop(m_frequencies, m_gainsDb, m_phasesDeg,
                                &m_openGainsDb, &m_openPhasesDeg);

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
    m_sweepFinished = true;
    applyDataToGraphs();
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
    m_openGainsDb.clear();
    m_openPhasesDeg.clear();
    m_satFlags.clear();
    m_sweepFinished = false;
    m_userAdjustedRanges = false;
    setClosedMarkerVisible(false);
    setOpenMarkerVisible(false);
    applyDataToGraphs();
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
}

void BodePlotWidget::setOpenLoopMode(bool openLoop)
{
    if (m_openLoopMode == openLoop) {
        return;
    }
    m_openLoopMode = openLoop;
    if (m_loopModeToggle && m_loopModeToggle->isChecked() != openLoop) {
        const QSignalBlocker blocker(m_loopModeToggle);
        m_loopModeToggle->setChecked(openLoop);
    }
    m_magnitudeGraph->setName(openLoop ? QStringLiteral("Open Magnitude") : QStringLiteral("Magnitude"));
    m_phaseGraph->setName(openLoop ? QStringLiteral("Open Phase") : QStringLiteral("Phase"));
    applyDataToGraphs();
    updateYRanges();
    updateMarker();
    updateCursorItems();
    m_magnitudePlot->replot(QCustomPlot::rpQueuedReplot);
    m_phasePlot->replot(QCustomPlot::rpQueuedReplot);
    emit loopModeChanged(openLoop);
}

void BodePlotWidget::applyDataToGraphs()
{
    if (m_frequencies.isEmpty()) {
        m_magnitudeGraph->data()->clear();
        m_phaseGraph->data()->clear();
        m_magnitudePointsGraph->data()->clear();
        m_phasePointsGraph->data()->clear();
        m_magnitudeSatGraph->data()->clear();
        m_phaseSatGraph->data()->clear();
        return;
    }

    const QVector<double> &activeGains = m_openLoopMode ? m_openGainsDb : m_gainsDb;
    const QVector<double> &activePhases = m_openLoopMode ? m_openPhasesDeg : m_phasesDeg;

    QVector<double> xGain;
    QVector<double> yGain;
    QVector<double> xPhase;
    QVector<double> yPhase;
    const bool applyDenoise = m_sweepFinished && m_frequencies.size() >= 3;
    const double maxGainDev = m_openLoopMode ? 1.0 : 0.5;
    const double maxPhaseDev = m_openLoopMode ? 3.0 : 2.5;
    SweepPlan::smoothAndInterpolatePchip(m_frequencies, activeGains, applyDenoise,
                                         maxGainDev, 12, &xGain, &yGain);
    SweepPlan::smoothAndInterpolatePchip(m_frequencies, activePhases, applyDenoise,
                                         maxPhaseDev, 12, &xPhase, &yPhase);

    m_magnitudeGraph->setData(xGain, yGain, true);
    m_phaseGraph->setData(xPhase, yPhase, true);
    m_magnitudePointsGraph->setData(m_frequencies, activeGains, true);
    m_phasePointsGraph->setData(m_frequencies, activePhases, true);

    QVector<double> satFreqs;
    QVector<double> satGains;
    QVector<double> satPhases;
    for (int i = 0; i < m_frequencies.size(); ++i) {
        if (i < m_satFlags.size() && m_satFlags.at(i) != 0) {
            satFreqs.append(m_frequencies.at(i));
            satGains.append(activeGains.at(i));
            satPhases.append(activePhases.at(i));
        }
    }
    m_magnitudeSatGraph->setData(satFreqs, satGains, true);
    m_phaseSatGraph->setData(satFreqs, satPhases, true);
}

void BodePlotWidget::updateRanges()
{
    const double lower = m_hasPlan ? m_fStartHz : (m_frequencies.isEmpty() ? 1.0 : m_frequencies.first());
    const double upper = m_hasPlan ? m_fEndHz : (m_frequencies.isEmpty() ? 1000.0 : m_frequencies.last());
    m_magnitudePlot->xAxis->setRange(lower, upper);
    m_phasePlot->xAxis->setRange(lower, upper);
    updateYRanges();
}

void BodePlotWidget::updateYRanges()
{
    const QVector<double> &activeGains = m_openLoopMode ? m_openGainsDb : m_gainsDb;
    const QVector<double> &activePhases = m_openLoopMode ? m_openPhasesDeg : m_phasesDeg;
    if (activeGains.isEmpty() || activePhases.isEmpty()) {
        m_magnitudePlot->yAxis->setRange(-30.0, 10.0);
        m_phasePlot->yAxis->setRange(-180.0, 90.0);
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
    m_magnitudePlot->yAxis->setRange(rangeFor(activeGains, 6.0));
    m_phasePlot->yAxis->setRange(rangeFor(activePhases, 30.0));
}

void BodePlotWidget::updateMarker()
{
    const double xLower = m_hasPlan ? m_fStartHz : (m_frequencies.isEmpty() ? 1.0 : m_frequencies.first());
    const double xUpper = m_hasPlan ? m_fEndHz : (m_frequencies.isEmpty() ? 1000.0 : m_frequencies.last());

    // Prefer the larger half of the logarithmic axis so captions stay visible.
    const auto align = [=](QCPItemText *label, double frequency) {
        const bool rightHalf = frequency * frequency > xLower * xUpper;
        label->setPositionAlignment((rightHalf ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignBottom);
        label->setPadding(QMargins(3, 0, 3, 1));
    };
    if (!m_openLoopMode) {
        setOpenMarkerVisible(false);
        double fc = 0.0;
        if (!SweepPlan::findMinus3dBFrequency(m_frequencies, m_gainsDb, &fc)) {
            setClosedMarkerVisible(false);
            return;
        }
        const double targetDb = m_gainsDb.first() - 3.0;
        m_minus3dBDbLine->point1->setCoords(xLower, targetDb);
        m_minus3dBDbLine->point2->setCoords(xUpper, targetDb);
        m_minus3dBFreqLine->point1->setCoords(fc, m_magnitudePlot->yAxis->range().lower - 1000.0);
        m_minus3dBFreqLine->point2->setCoords(fc, m_magnitudePlot->yAxis->range().upper + 1000.0);
        align(m_minus3dBCaption, fc);
        m_minus3dBCaption->position->setCoords(fc, targetDb);
        m_minus3dBCaption->setText(QStringLiteral(" -3dB: %1 Hz").arg(fc, 0, 'f', fc < 100.0 ? 2 : 1));
        setClosedMarkerVisible(true);
        return;
    }

    setClosedMarkerVisible(false);
    double crossoverHz = 0.0;
    double pmDeg = 0.0;
    if (!SweepPlan::findPhaseMargin(m_frequencies, m_openGainsDb, m_openPhasesDeg,
                                    &crossoverHz, &pmDeg)) {
        setOpenMarkerVisible(false);
        return;
    }
    m_zeroDbLine->point1->setCoords(xLower, 0.0);
    m_zeroDbLine->point2->setCoords(xUpper, 0.0);
    m_crossoverFreqLine->point1->setCoords(crossoverHz, m_magnitudePlot->yAxis->range().lower - 1000.0);
    m_crossoverFreqLine->point2->setCoords(crossoverHz, m_magnitudePlot->yAxis->range().upper + 1000.0);
    align(m_crossoverCaption, crossoverHz);
    align(m_pmCaption, crossoverHz);
    m_crossoverCaption->position->setCoords(crossoverHz, 0.0);
    m_crossoverCaption->setText(QStringLiteral(" 0dB: %1 Hz")
                                    .arg(crossoverHz, 0, 'f', crossoverHz < 100.0 ? 2 : 1));

    m_minus180DegLine->point1->setCoords(xLower, -180.0);
    m_minus180DegLine->point2->setCoords(xUpper, -180.0);
    m_pmFreqLine->point1->setCoords(crossoverHz, m_phasePlot->yAxis->range().lower - 1000.0);
    m_pmFreqLine->point2->setCoords(crossoverHz, m_phasePlot->yAxis->range().upper + 1000.0);
    m_pmCaption->position->setCoords(crossoverHz, pmDeg - 180.0);
    m_pmCaption->setText(QStringLiteral(" PM: %1 deg").arg(pmDeg, 0, 'f', 1));
    setOpenMarkerVisible(true);
}

void BodePlotWidget::setClosedMarkerVisible(bool visible)
{
    m_minus3dBDbLine->setVisible(visible);
    m_minus3dBFreqLine->setVisible(visible);
    m_minus3dBCaption->setVisible(visible);
}

void BodePlotWidget::setOpenMarkerVisible(bool visible)
{
    m_zeroDbLine->setVisible(visible);
    m_crossoverFreqLine->setVisible(visible);
    m_crossoverCaption->setVisible(visible);
    m_minus180DegLine->setVisible(visible);
    m_pmFreqLine->setVisible(visible);
    m_pmCaption->setVisible(visible);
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
    m_cursorMagnitudeRing->setVisible(valueVisible);
    m_cursorPhaseRing->setVisible(valueVisible);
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
    const double magnitude = valueAtCursor(m_magnitudeGraph);
    const double phase = valueAtCursor(m_phaseGraph);
    m_cursorMagnitudeRing->position->setCoords(frequency, magnitude);
    m_cursorPhaseRing->position->setCoords(frequency, phase);
    const auto range = m_magnitudePlot->xAxis->range();
    const auto side = frequency * frequency > range.lower * range.upper ? Qt::AlignRight : Qt::AlignLeft;
    m_cursorMagnitudeText->setPositionAlignment(side | Qt::AlignTop);
    m_cursorPhaseText->setPositionAlignment(side | Qt::AlignTop);
    m_cursorMagnitudeText->position->setCoords(frequency, m_magnitudePlot->yAxis->range().upper);
    m_cursorPhaseText->position->setCoords(frequency, m_phasePlot->yAxis->range().upper);
    m_cursorMagnitudeText->setText(QStringLiteral("%1 Hz  %2 dB").arg(frequency, 0, 'g', 5).arg(magnitude, 0, 'f', 2));
    m_cursorPhaseText->setText(QStringLiteral("%1 Hz  %2 degree").arg(frequency, 0, 'g', 5).arg(phase, 0, 'f', 1));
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

bool BodePlotWidget::phaseMarginDeg(double *pmDeg, double *crossoverHz) const
{
    return SweepPlan::findPhaseMargin(m_frequencies, m_openGainsDb, m_openPhasesDeg,
                                      crossoverHz, pmDeg);
}

int BodePlotWidget::saturatedPointCount() const
{
    int count = 0;
    for (const quint8 flag : m_satFlags) {
        if (flag != 0) {
            ++count;
        }
    }
    return count;
}

bool BodePlotWidget::exportCsv(const QString &path) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    QTextStream stream(&file);
    stream << SweepPlan::csvHeaderWithOpenLoop();
    for (int i = 0; i < m_frequencies.size(); ++i) {
        const double openGain = i < m_openGainsDb.size() ? m_openGainsDb.at(i) : 0.0;
        const double openPhase = i < m_openPhasesDeg.size() ? m_openPhasesDeg.at(i) : 0.0;
        const quint8 sat = i < m_satFlags.size() ? m_satFlags.at(i) : 0;
        stream << SweepPlan::csvRowWithOpenLoop(m_frequencies.at(i),
                                                m_gainsDb.at(i),
                                                m_phasesDeg.at(i),
                                                openGain,
                                                openPhase,
                                                sat);
    }
    return true;
}

void BodePlotWidget::setExportEnabled(bool enabled)
{
    m_exportButton->setEnabled(enabled);
}

#include "bodeplot.h"
#include "plotwidget.h"
#include "waveformuistyle.h"
#include "third_party/qcustomplot/qcustomplot.h"

#include <QAbstractButton>
#include <QApplication>
#include <QFrame>
#include <QMouseEvent>
#include <QToolButton>
#include <QWheelEvent>

#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace {
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

bool close(double a, double b)
{
    return std::abs(a - b) < 1e-8;
}

QRect alphaBounds(const QPixmap &pixmap)
{
    const QImage image = pixmap.toImage();
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > 8) {
                bounds |= QRect(x, y, 1, 1);
            }
        }
    }
    return bounds;
}

void render(BodePlotWidget &widget, const QList<QCustomPlot *> &plots)
{
    QApplication::processEvents();
    for (auto *plot : plots) {
        plot->replot();
    }
    QApplication::processEvents();
}

void mouse(QCustomPlot *plot, QEvent::Type type, QPoint position)
{
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, position, plot->mapToGlobal(position), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(plot, &event);
}

void zoom(QCustomPlot *plot, int delta = 120)
{
    const QPoint center = plot->axisRect()->rect().center();
    QWheelEvent wheel(center, plot->mapToGlobal(center), QPoint(), QPoint(0, delta),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(plot, &wheel);
}

QCPItemStraightLine *cursor(QCustomPlot *plot)
{
    for (int i = 0; i < plot->itemCount(); ++i) {
        auto *line = qobject_cast<QCPItemStraightLine *>(plot->item(i));
        if (line && line->pen().color() == QColor("#f2c94c")) {
            return line;
        }
    }
    return nullptr;
}

QCPItemTracer *cursorRing(QCustomPlot *plot)
{
    for (int i = 0; i < plot->itemCount(); ++i) {
        auto *ring = qobject_cast<QCPItemTracer *>(plot->item(i));
        if (ring && ring->style() == QCPItemTracer::tsCircle)
            return ring;
    }
    return nullptr;
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    BodePlotWidget widget;
    widget.setStyleSheet(QStringLiteral(
        "QWidget {background:white;} QToolButton#bodeCursorButton,"
        "QToolButton#bodeCursorButton:hover, QToolButton#bodeCursorButton:checked "
        "{background:transparent;border:none;padding:0;margin:0;}"));
    widget.resize(1200, 800);
    widget.show();
    const auto plots = widget.findChildren<QCustomPlot *>();
    require(plots.size() == 2, "Expected two plots");
    auto *magnitude = plots[0];
    auto *phase = plots[1];
    auto *button = widget.findChild<QToolButton *>(QStringLiteral("bodeCursorButton"));
    auto *frame = widget.findChild<QFrame *>(QStringLiteral("bodePlotFrame"));
    require(button && frame, "Missing cursor button or plot frame");
    auto *fitButton = widget.findChild<QToolButton *>(QStringLiteral("bodeAutoScaleButton"));
    require(fitButton && !fitButton->isCheckable() && !fitButton->icon().isNull() &&
            fitButton->size() == button->size(), "Missing Bode auto-scale action");
    auto *loopToggle = widget.findChild<QAbstractButton *>(QStringLiteral("bodeLoopModeToggle"));
    require(loopToggle != nullptr && !loopToggle->isChecked() && !widget.openLoopMode(),
            "Loop mode toggle must default to Close Loop");
    require(loopToggle->mapTo(&widget, QPoint()).x() == 0,
            "Loop mode toggle is not at toolbar left edge");
    auto *saveButton = widget.findChild<QToolButton *>(QStringLiteral("bodeSaveButton"));
    require(saveButton && !saveButton->isEnabled(), "Export must start disabled");
    require(saveButton->size() == button->size() && saveButton->iconSize() == button->iconSize(),
            "Export button geometry differs from waveform controls");
    require(!saveButton->icon().isNull(), "Missing save resource");
    require(saveButton->mapTo(&widget, QPoint()).x() > loopToggle->mapTo(&widget, QPoint()).x(),
            "Export button must sit to the right of loop mode toggle");
    bool requested = false;
    QObject::connect(&widget, &BodePlotWidget::exportRequested, &widget, [&]() { requested = true; });
    widget.setExportEnabled(true);
    saveButton->click();
    require(requested, "Export signal not emitted");
    // Compare to real Debug controls using the exact same asset renderer.
    const QPixmap cursorPixmap = WaveformUi::iconPixmap(QStringLiteral(":/cursor.png"), QColor("#2d2d2d"));
    const QRect cursorBounds = alphaBounds(cursorPixmap);
    const int cursorExtent = qMax(cursorBounds.width(), cursorBounds.height());
    for (const auto &path : {QStringLiteral(":/wave_auto_scale.png"),
                             QStringLiteral(":/wave_zoom_vertical.png"),
                             QStringLiteral(":/wave_zoom_horizontal.png")}) {
        auto *debugButton = WaveformUi::makeButton(&widget, path, QString());
        debugButton->hide();
        require(button->size() == debugButton->size() && button->iconSize() == debugButton->iconSize(),
                "Cursor button geometry differs from Debug controls");
        const QPixmap debugPixmap = WaveformUi::iconPixmap(path, QColor("#2d2d2d"));
        const QRect debugBounds = alphaBounds(debugPixmap);
        require(std::abs(cursorExtent - qMax(debugBounds.width(), debugBounds.height())) <= 1,
                "Cursor effective icon extent differs from Debug icons");
    }
    require(cursorExtent <= 14 * cursorPixmap.devicePixelRatio(), "Cursor icon exceeds 14 logical pixels");
    AxisPlotWidget debugWidget;
    debugWidget.setAxisInfo(QStringLiteral("current"), QStringLiteral("A"));
    debugWidget.resize(1200, 360);
    debugWidget.show();
    auto *debugPlot = debugWidget.findChild<QCustomPlot *>();
    require(debugPlot != nullptr, "Missing Debug plot reference");
    // Compare actual native-buffer pixels before/after a stale DPI ratio, as
    // happens when a preloaded page moves between differently scaled screens.
    debugWidget.setAvailableChannels({{QStringLiteral("ia"), QStringLiteral("ia"), QColor("#FF0080")}});
    debugWidget.setEnabledChannels({QStringLiteral("ia")});
    require(!debugWidget.hasEnabledData(), "Empty channel reports data");
    QHash<QString, PlotSeriesBatch> history;
    history.insert(QStringLiteral("ia"), {{0.0, 0.001, 60.0, 60.001}, {1, 2, 3, 4}});
    debugWidget.appendSamples(history);
    const auto snapshot = debugWidget.channelSnapshot(QStringLiteral("ia"), 0.001);
    require(snapshot.size() == 3 && close(snapshot.first().time, 0.001), "60 second boundary incorrect");
    const auto interval = debugWidget.channelSnapshot("ia", 0.001, 60.0);
    require(interval.size() == 2 && interval.first().value == 2 && interval.last().value == 3,
            "Waveform interval must include both endpoints without neighbouring samples");
    require(debugWidget.channelSnapshot("ia", 0.002, 59.999).isEmpty()
            && debugWidget.channelSnapshot("ia", 60.001, 0.0).isEmpty(), "Empty waveform intervals");
    debugWidget.trimBefore(0.001);
    require(debugWidget.channelSnapshot(QStringLiteral("ia"), 0).size() == 3, "History not trimmed");
    debugWidget.setEnabledChannels({});
    require(!debugWidget.hasEnabledData(), "Disabled history reports enabled data");
    debugWidget.setEnabledChannels({QStringLiteral("ia")});
    require(debugWidget.hasEnabledData(), "Re-enabled history missing");
    debugWidget.appendSamples({{QStringLiteral("ia"), {{60.002}, {5}}}});
    debugWidget.clearData();
    require(snapshot.size() == 3 && close(snapshot.last().value, 4), "Snapshot changed with live data");
    require(!debugWidget.hasEnabledData(), "Clear did not remove export data");
    PlotSeriesBatch samples;
    for (int i = 0; i <= 1000; ++i) {
        samples.keys.append(i / 1000.0);
        samples.values.append(std::sin(i / 1000.0 * 12.0));
    }
    debugWidget.appendSamples({{QStringLiteral("ia"), samples}});
    debugPlot->replot();
    QApplication::processEvents();
    for (auto *plot : {debugPlot, magnitude, phase}) {
        plot->replot();
        QApplication::processEvents();
        const QImage reference = plot->grab().toImage();
        const QCPRange xRange = plot->xAxis->range();
        const QCPRange yRange = plot->yAxis->range();
        const int samplesBefore = plot->graphCount() ? plot->graph(0)->dataCount() : 0;
        plot->setBufferDevicePixelRatio(plot->devicePixelRatioF() * 0.8);
        plot->replot();
        require(plot->grab().toImage() == reference,
                "Replot after DPI change altered native pixels or glyphs");
        plot->setBufferDevicePixelRatio(plot->devicePixelRatioF() * 0.8);
        plot->update();
        QApplication::processEvents();
        require(plot->grab().toImage() == reference,
                "Paint after DPI change stretched stale buffers");
        require(plot->xAxis->range() == xRange && plot->yAxis->range() == yRange &&
                (!plot->graphCount() || plot->graph(0)->dataCount() == samplesBefore),
                "DPI refresh changed ranges or acquired data");
    }
    debugWidget.resize(400, 72);
    QApplication::processEvents();
    debugPlot->replot();
    const auto compactTicks = debugPlot->yAxis->tickVector();
    for (int i = 1; i < compactTicks.size(); ++i) {
        require(std::abs(debugPlot->yAxis->coordToPixel(compactTicks.at(i)) -
                         debugPlot->yAxis->coordToPixel(compactTicks.at(i - 1))) >=
                    QFontMetrics(debugPlot->yAxis->tickLabelFont()).height(),
                "Compact waveform labels overlap");
    }
    const qreal dpr = widget.devicePixelRatioF();
    for (const QSize size : {QSize(1200, 800), QSize(700, 500),
                            QSize(qRound(2560 / dpr) - 500, qRound(1440 / dpr) - 70),
                            QSize(qRound(1920 / dpr) - 500, qRound(1080 / dpr) - 70),
                            QSize(qRound(1366 / dpr) - 500, qRound(768 / dpr) - 70),
                            QSize(qRound(1280 / dpr) - 500, qRound(720 / dpr) - 70)}) {
        widget.resize(size);
        render(widget, plots);
        const QRect buttonRect(button->mapTo(&widget, QPoint()), button->size());
        require(!frame->isAncestorOf(button) && buttonRect.bottom() < frame->geometry().top(),
                "Cursor control must be entirely above the outer plot border");
        require(buttonRect.right() == frame->geometry().right(), "Cursor/frame right edges differ");
        const QRect fitRect(fitButton->mapTo(&widget, QPoint()), fitButton->size());
        require(fitRect.top() == buttonRect.top() && fitRect.right() < buttonRect.left() &&
                fitRect.left() > saveButton->mapTo(&widget, saveButton->rect().topRight()).x(),
                "Auto-scale must sit between export and cursor");
        for (auto *plot : plots) {
            require(plot->legend->outerRect().bottom() < plot->axisRect()->rect().top(),
                    "Legend overlaps the coordinate area");
            require(std::abs(plot->legend->outerRect().right() - plot->axisRect()->rect().right()) <= 1,
                    "Legend must align with the coordinate area's right edge");
            require(plot->legend->brush().style() == Qt::NoBrush &&
                    plot->legend->borderPen().style() == Qt::NoPen,
                    "Legend must have no background or border");
            require(plot->xAxis2->visible(), "Top coordinate border is missing");
            require(plot->yAxis2->visible() && !plot->yAxis2->ticks() && !plot->yAxis2->tickLabels(),
                    "Right coordinate border is missing or contains duplicate ticks");
            require(!plot->yAxis2->grid()->visible() && !plot->xAxis2->grid()->visible(),
                    "Secondary axes draw duplicate grid lines");
            require(plot->axisRect()->margins().left() == debugPlot->axisRect()->margins().left() &&
                    plot->axisRect()->margins().right() == debugPlot->axisRect()->margins().right(),
                    "Coordinate side margins differ from Debug");
            for (QCPAxis *axis : {plot->xAxis, plot->yAxis, plot->xAxis2, plot->yAxis2}) {
                require(axis->basePen() == debugPlot->xAxis->basePen() &&
                        axis->tickPen() == debugPlot->xAxis->tickPen() &&
                        axis->subTickPen() == debugPlot->xAxis->subTickPen(),
                        "Coordinate line style differs from Debug");
                require(axis->grid()->pen() == debugPlot->xAxis->grid()->pen() &&
                        axis->grid()->zeroLinePen() == axis->grid()->pen() &&
                        axis->basePen().isCosmetic() && !axis->antialiased(),
                        "Grid lines must share a crisp uniform physical-pixel stroke");
            }
            // Check actual border rasterization rather than visibility flags.
            const QPixmap rendered = plot->toPixmap(plot->width(), plot->height(), 1.0);
            const QImage pixels = rendered.toImage();
            const int rightEdge = plot->axisRect()->rect().right() + 1;
            const QColor border = plot->yAxis2->basePen().color();
            for (int y = plot->axisRect()->rect().top(); y <= plot->axisRect()->rect().bottom(); ++y) {
                require(pixels.pixelColor(rightEdge, y) == border, "Rendered right coordinate edge has a gap");
            }
        }
        require(magnitude->axisRect()->rect().left() == phase->axisRect()->rect().left() &&
                magnitude->axisRect()->rect().right() == phase->axisRect()->rect().right(),
                "Frequency coordinates must align vertically");
    }

    AxisPlotWidget voltageWidget;
    voltageWidget.setAxisInfo("current", "A", "voltage", "V");
    debugWidget.alignRightMarginWith(&voltageWidget);
    auto *voltagePlot = voltageWidget.findChild<QCustomPlot *>();
    auto *voltageAxis = voltagePlot->yAxis2;
    for (int width : {420, 1200}) {
        voltageWidget.resize(width, 210);
        debugWidget.resize(width, 210);
        voltageWidget.show();
        QApplication::processEvents();
        for (double span : {0.1, 0.005, 10.0}) {
            voltageAxis->setRange(24 - span, 24 + span);
            voltagePlot->replot();
            QApplication::processEvents();
            int widest = 0;
            for (const auto &tick : voltageAxis->tickVectorLabels())
                widest = qMax(widest, QFontMetrics(voltageAxis->tickLabelFont()).horizontalAdvance(tick));
            const int required = widest + voltageAxis->tickLabelPadding() + voltageAxis->labelPadding()
                                 + QFontMetrics(voltageAxis->labelFont()).height();
            require(voltagePlot->axisRect()->margins().right() >= required,
                    "Voltage title clipped by decimal ticks");
            require(debugPlot->axisRect()->rect().right() == voltagePlot->axisRect()->rect().right(),
                    "Waveform plots lost alignment after voltage rescaling");
        }
    }

    magnitude->xAxis->setRange(2, 200);
    require(phase->xAxis->range() == magnitude->xAxis->range(), "Magnitude range did not propagate");
    phase->xAxis->setRange(5, 500);
    require(phase->xAxis->range() == magnitude->xAxis->range(), "Phase range did not propagate");
    render(widget, plots);
    for (auto *plot : plots) {
        const QPoint center = plot->axisRect()->rect().center();
        const QCPRange before = plot->xAxis->range();
        zoom(plot);
        require(!(before == plot->xAxis->range()), "Wheel zoom did not change the frequency range");
        require(phase->xAxis->range() == magnitude->xAxis->range(), "Wheel zoom ranges differ");
        const QCPRange beforePan = plot->xAxis->range();
        mouse(plot, QEvent::MouseButtonPress, center);
        mouse(plot, QEvent::MouseMove, center + QPoint(35, 0));
        mouse(plot, QEvent::MouseButtonRelease, center + QPoint(35, 0));
        require(!(beforePan == plot->xAxis->range()), "Drag did not change the frequency range");
        require(phase->xAxis->range() == magnitude->xAxis->range(), "Pan ranges differ");
    }

    fitButton->click();
    require(magnitude->xAxis->range() == QCPRange(1, 1000) && phase->xAxis->range() == QCPRange(1, 1000) &&
            magnitude->yAxis->range() == QCPRange(-30, 10) && phase->yAxis->range() == QCPRange(-180, 90),
            "Auto-scale did not restore empty plots after zoom and pan");
    button->click();
    require(cursor(magnitude) && cursor(phase), "Enabled cursor must be yellow");
    auto *gainRing = cursorRing(magnitude);
    auto *phaseRing = cursorRing(phase);
    require(gainRing && phaseRing && !gainRing->visible() && !phaseRing->visible(),
            "Empty plots must not show cursor rings");
    for (auto *plot : plots) {
        require(cursor(plot)->visible(), "Empty plot cursor must be visible");
        const QRect rect = plot->axisRect()->rect();
        mouse(plot, QEvent::MouseButtonPress, rect.center());
        mouse(plot, QEvent::MouseMove, rect.center() + QPoint(50, 0));
        mouse(plot, QEvent::MouseButtonRelease, rect.center() + QPoint(50, 0));
        require(close(cursor(magnitude)->point1->key(), cursor(phase)->point1->key()),
                "Cursor frequencies differ");
        require(close(magnitude->xAxis->coordToPixel(cursor(magnitude)->point1->key()),
                      phase->xAxis->coordToPixel(cursor(phase)->point1->key())),
                "Cursor vertical lines are misaligned");
        for (int i = 0; i < plot->itemCount(); ++i) {
            auto *text = qobject_cast<QCPItemText *>(plot->item(i));
            require(!text || !text->visible(), "Empty plot must not show measured values");
        }
    }
    widget.setPlan(1, 1000);
    widget.beginSweep();
    widget.addPoint(1, 0, -2, 0);
    widget.addPoint(10, -0.5, -15, 0);
    widget.addPoint(100, -3, -45, 0x01);
    widget.addPoint(1000, -20, -100, 0);
    widget.finishSweep();
    require(widget.saturatedPointCount() == 1, "Expected 1 saturated point");
    const auto checkFit = [&] {
        const auto gainRange = magnitude->yAxis->range();
        const auto phaseRange = phase->yAxis->range();
        const auto frequency = cursor(magnitude)->point1->key();
        const bool open = widget.openLoopMode();
        zoom(magnitude);
        zoom(phase);
        require(magnitude->yAxis->range() != gainRange && phase->yAxis->range() != phaseRange,
                "Expected zoom on both vertical axes");
        fitButton->click();
        require(magnitude->xAxis->range() == QCPRange(1, 1000) && phase->xAxis->range() == QCPRange(1, 1000) &&
                magnitude->yAxis->range() == gainRange && phase->yAxis->range() == phaseRange,
                "Auto-scale must restore the original sweep view");
        require(widget.openLoopMode() == open && widget.frequencies().size() == 4 &&
                button->isChecked() && close(cursor(magnitude)->point1->key(), frequency),
                "Auto-scale changed loop mode, sweep data or cursor");
        require(gainRing->visible() && phaseRing->visible() &&
                close(gainRing->position->key(), frequency) && close(phaseRing->position->key(), frequency),
                "Auto-scale lost the cursor rings");
    };
    checkFit();
    loopToggle->click();
    require(widget.openLoopMode() && loopToggle->isChecked(), "Loop toggle failed to switch to Open Loop");
    checkFit();
    render(widget, plots);
    loopToggle->click();
    require(!widget.openLoopMode() && !loopToggle->isChecked(), "Loop toggle failed to switch back to Close Loop");
    widget.resize(1200, 800);
    render(widget, plots);
    require(phase->yAxis->label() == QStringLiteral("degree"), "Incorrect phase unit");
    if (argc > 1) {
        require(widget.grab().save(QString::fromLocal8Bit(argv[1])), "Could not save UI preview");
    }
    widget.setPlan(10, 100);
    widget.beginSweep();
    widget.addPoint(10, -1, -10);
    zoom(phase, -120);
    fitButton->click();
    widget.addPoint(100, -3, -50);
    require(phase->xAxis->range() == QCPRange(10, 100) && phase->yAxis->range().contains(-50),
            "Auto-scale must resume following incoming sweep data");
    const int cursorX = qRound(magnitude->xAxis->coordToPixel(std::sqrt(1000.0)));
    const QPoint midpoint(cursorX, magnitude->axisRect()->rect().center().y());
    mouse(magnitude, QEvent::MouseButtonPress, midpoint);
    mouse(magnitude, QEvent::MouseButtonRelease, midpoint);
    for (auto *plot : plots) {
        bool correctReadout = false;
        for (int i = 0; i < plot->itemCount(); ++i) {
            auto *text = qobject_cast<QCPItemText *>(plot->item(i));
            if (text && text->visible()) {
                const QString suffix = plot == magnitude ? QStringLiteral(" -2.00 dB")
                                                         : QStringLiteral(" -30.0 degree");
                correctReadout |= text->text().endsWith(suffix);
            }
        }
        require(correctReadout, "Cursor must interpolate both values at the same actual frequency");
    }
    const auto checkRings = [&] {
        const double frequency = cursor(phase)->point1->key();
        const double fraction = std::log10(frequency / 10.0);
        require(gainRing->visible() && phaseRing->visible() &&
                close(gainRing->position->key(), frequency) && close(phaseRing->position->key(), frequency) &&
                close(gainRing->position->value(), -1 - 2 * fraction) &&
                close(phaseRing->position->value(), -10 - 40 * fraction),
                "Cursor rings must follow both curves at the shared log frequency");
    };
    checkRings();
    const QPoint start = phase->axisRect()->rect().center();
    const QPoint end = start + QPoint(phase->axisRect()->width() / 4, 0);
    mouse(phase, QEvent::MouseButtonPress, start);
    mouse(phase, QEvent::MouseMove, end);
    require(gainRing->position->key() > 50, "Dragging the phase cursor did not move the gain ring");
    checkRings();
    mouse(phase, QEvent::MouseButtonRelease, end);
    button->click();
    require(!gainRing->visible() && !phaseRing->visible(), "Disabled cursor left visible rings");
    button->click();
    checkRings();
    widget.clearData();
    require(!gainRing->visible() && !phaseRing->visible(), "Cleared data left visible rings");
    require(cursor(magnitude)->visible() && cursor(phase)->visible(), "Clear hid the enabled cursor");
    std::puts("Bode layout, shared frequency ranges, wheel/pan and cursor checks passed.");
    return 0;
}

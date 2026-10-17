#include "waveformuistyle.h"
#include "third_party/qcustomplot/qcustomplot.h"

#include <QHash>
#include <QEvent>
#include <QImage>
#include <QPainter>
#include <QToolButton>

namespace {
class PlotDpiMonitor final : public QObject
{
public:
    explicit PlotDpiMonitor(QCustomPlot *plot)
        : QObject(plot), m_plot(plot)
    {
        plot->installEventFilter(this);
        // QCustomPlot initializes this ratio only in its constructor. Pages
        // are preloaded while hidden and may later appear on another screen.
        connect(plot, &QCustomPlot::beforeReplot, this, [this]() { syncPixelRatio(); });
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_plot) {
            switch (event->type()) {
            case QEvent::Paint:
                // Also handles a DPI change without a resize or new samples.
                // Refresh buffers before QCustomPlot paints them on screen.
                if (syncPixelRatio()) {
                    m_plot->replot(QCustomPlot::rpQueuedRefresh);
                }
                break;
            case QEvent::Show:
            case QEvent::ScreenChangeInternal:
                m_plot->replot(QCustomPlot::rpQueuedReplot);
                break;
            default:
                break;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QCustomPlot *m_plot;

    bool syncPixelRatio()
    {
        const qreal ratio = m_plot->devicePixelRatioF();
        if (qFuzzyCompare(m_plot->bufferDevicePixelRatio(), ratio)) {
            return false;
        }
        m_plot->setBufferDevicePixelRatio(ratio);
        return true;
    }
};
}

namespace WaveformUi {
void configurePlotRendering(QCustomPlot *plot)
{
    new PlotDpiMonitor(plot);
    // Draw glyphs directly into the native-resolution plot buffer. Cached
    // label pixmaps use separately rounded sizes/offsets at fractional DPI
    // and can clip strokes or be resampled after a screen transition.
    plot->setPlottingHint(QCP::phCacheLabels, false);
}

QPixmap iconPixmap(const QString &path, const QColor &color, int logicalSize)
{
    static QHash<QString, QPixmap> cache;
    const QString key = path + QLatin1Char('|') + color.name(QColor::HexArgb) +
                        QLatin1Char('|') + QString::number(logicalSize);
    const auto cached = cache.constFind(key);
    if (cached != cache.cend()) {
        return cached.value();
    }
    QImage source(path);
    if (source.isNull()) {
        return {};
    }
    source = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QRect effective;
    for (int y = 0; y < source.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(source.constScanLine(y));
        for (int x = 0; x < source.width(); ++x) {
            if (qAlpha(line[x]) > 8) {
                effective |= QRect(x, y, 1, 1);
            }
        }
    }
    if (!effective.isValid()) {
        return {};
    }
    constexpr qreal dpr = 4.0;
    const QSize target(qRound(logicalSize * dpr), qRound(logicalSize * dpr));
    QImage canvas(target, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    const QImage cropped = source.copy(effective);
    const int inset = qRound(IconInset * dpr);
    const QSize contentSize(qMax(1, target.width() - 2 * inset),
                            qMax(1, target.height() - 2 * inset));
    const QSize scaledSize = cropped.size().scaled(contentSize, Qt::KeepAspectRatio);
    const QRect targetRect(QPoint((target.width() - scaledSize.width()) / 2,
                                  (target.height() - scaledSize.height()) / 2), scaledSize);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(targetRect, cropped);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(canvas.rect(), color);
    painter.end();
    QPixmap result = QPixmap::fromImage(canvas);
    result.setDevicePixelRatio(dpr);
    cache.insert(key, result);
    return result;
}

QIcon icon(const QString &path, const QColor &normal)
{
    QIcon result;
    result.addPixmap(iconPixmap(path, normal), QIcon::Normal, QIcon::Off);
    result.addPixmap(iconPixmap(path, QColor("#b8c0cc")), QIcon::Disabled, QIcon::Off);
    return result;
}

QToolButton *makeButton(QWidget *parent, const QString &path, const QString &tooltip, bool checkable)
{
    auto *button = new QToolButton(parent);
    button->setAutoRaise(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCheckable(checkable);
    button->setFixedSize(ButtonSize, ButtonSize);
    button->setIcon(icon(path));
    button->setIconSize(QSize(IconSize, IconSize));
    button->setToolTip(tooltip);
    button->setStyleSheet(QStringLiteral(
        "QToolButton { border:none; background:transparent; padding:0; }"
        "QToolButton:hover, QToolButton:pressed, QToolButton:checked { background:transparent; }"));
    return button;
}

void styleAxis(QCPAxis *axis)
{
    // Cosmetic pens remain one physical pixel wide at fractional Windows DPI.
    QPen axisPen(QColor("#b8c4d4"), 1.0);
    axisPen.setCosmetic(true);
    QPen gridPen = axisPen;
    gridPen.setStyle(Qt::DashLine);
    axis->setBasePen(axisPen);
    axis->setTickPen(axisPen);
    axis->setSubTickPen(axisPen);
    axis->setTickLabelColor(QColor("#5f6e83"));
    axis->setLabelColor(QColor("#5f6e83"));
    // Match the 12 logical-pixel UI font; Qt scales it once for the screen.
    QFont axisFont = axis->tickLabelFont();
    axisFont.setPixelSize(12);
    axis->setTickLabelFont(axisFont);
    axis->setLabelFont(axisFont);
    axis->setAntialiased(false);
    axis->grid()->setPen(gridPen);
    axis->grid()->setZeroLinePen(gridPen);
    axis->grid()->setAntialiased(false);
    axis->grid()->setAntialiasedZeroLine(false);
    axis->grid()->setSubGridVisible(false);
    axis->setPadding(2);
}
}

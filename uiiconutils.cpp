#include "uiiconutils.h"

#include <QAbstractButton>
#include <QEvent>
#include <QHash>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

namespace {

QRect effectiveBounds(const QImage &image, UiIconUtils::BoundsMode mode)
{
    int minX = image.width();
    int minY = image.height();
    int maxX = -1;
    int maxY = -1;

    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (alpha < 16) {
                continue;
            }

            bool visible = true;
            if (mode == UiIconUtils::BoundsMode::DarkPixels) {
                const int luminance = (qRed(pixel) * 299 + qGreen(pixel) * 587 + qBlue(pixel) * 114) / 1000;
                visible = luminance <= 160;
            } else if (mode == UiIconUtils::BoundsMode::NonWhite) {
                const int distanceFromWhite = 255 - qMin(qRed(pixel), qMin(qGreen(pixel), qBlue(pixel)));
                visible = distanceFromWhite >= 12;
            }

            if (!visible) {
                continue;
            }
            minX = qMin(minX, x);
            minY = qMin(minY, y);
            maxX = qMax(maxX, x);
            maxY = qMax(maxY, y);
        }
    }

    return maxX >= minX && maxY >= minY
               ? QRect(minX, minY, maxX - minX + 1, maxY - minY + 1)
               : QRect();
}

QString cacheKey(const QString &path,
                 const QSize &canvasSize,
                 const QSize &contentSize,
                 UiIconUtils::BoundsMode boundsMode,
                 const QColor &tint,
                 qreal opacity,
                 qreal dpr)
{
    return QStringLiteral("%1|%2x%3|%4x%5|%6|%7|%8|%9")
        .arg(path)
        .arg(canvasSize.width())
        .arg(canvasSize.height())
        .arg(contentSize.width())
        .arg(contentSize.height())
        .arg(int(boundsMode))
        .arg(tint.isValid() ? tint.name(QColor::HexArgb) : QStringLiteral("native"))
        .arg(qRound(opacity * 1000.0))
        .arg(qRound(dpr * 100.0));
}

QImage preparedSource(const QString &resourcePath, UiIconUtils::BoundsMode boundsMode)
{
    static QHash<QString, QImage> cache;
    const QString key = QStringLiteral("%1|%2").arg(resourcePath).arg(int(boundsMode));
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd()) {
        return cached.value();
    }

    QImage source(resourcePath);
    if (source.isNull()) {
        return {};
    }
    source = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    constexpr int BoundsAnalysisMaxSize = 512;
    if (source.width() > BoundsAnalysisMaxSize || source.height() > BoundsAnalysisMaxSize) {
        source = source.scaled(QSize(BoundsAnalysisMaxSize, BoundsAnalysisMaxSize),
                               Qt::KeepAspectRatio,
                               Qt::SmoothTransformation);
    }

    const QRect bounds = effectiveBounds(source, boundsMode);
    if (!bounds.isValid()) {
        return {};
    }

    QImage cropped = source.copy(bounds);
    if (boundsMode == UiIconUtils::BoundsMode::NonWhite) {
        for (int y = 0; y < cropped.height(); ++y) {
            QRgb *line = reinterpret_cast<QRgb *>(cropped.scanLine(y));
            for (int x = 0; x < cropped.width(); ++x) {
                const QRgb pixel = line[x];
                if (qAlpha(pixel) < 16) {
                    // Transparent PNG pixels often carry black RGB values; never turn
                    // those padding pixels into an opaque rectangle.
                    line[x] = qRgba(0, 0, 0, 0);
                    continue;
                }
                const int distanceFromWhite = 255 - qMin(qRed(pixel), qMin(qGreen(pixel), qBlue(pixel)));
                line[x] = qRgba(qRed(pixel), qGreen(pixel), qBlue(pixel),
                                qBound(0, distanceFromWhite * 3, 255));
            }
        }
    }

    constexpr int CachedSourceMaxSize = 256;
    if (cropped.width() > CachedSourceMaxSize || cropped.height() > CachedSourceMaxSize) {
        cropped = cropped.scaled(QSize(CachedSourceMaxSize, CachedSourceMaxSize),
                                 Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);
    }

    cache.insert(key, cropped);
    return cropped;
}

class RowActionIconEngine final : public QIconEngine
{
public:
    RowActionIconEngine(UiIconUtils::RowActionGlyph glyph, bool hovered)
        : m_glyph(glyph)
        , m_hovered(hovered)
    {
    }

    QIconEngine *clone() const override
    {
        return new RowActionIconEngine(m_glyph, m_hovered);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const qreal effectiveScale = scale > 0.0 ? scale : 1.0;
        const QSize pixelSize(qMax(1, size.width()), qMax(1, size.height()));
        QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            paint(&painter, QRect(QPoint(0, 0), pixelSize), mode, state);
        }
        QPixmap pm = QPixmap::fromImage(image);
        pm.setDevicePixelRatio(effectiveScale);
        return pm;
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const qreal side = qMin(rect.width(), rect.height());
        painter->translate(rect.x() + (rect.width() - side) * 0.5,
                           rect.y() + (rect.height() - side) * 0.5);
        painter->scale(side / 16.0, side / 16.0);

        const bool active = m_hovered || mode == QIcon::Active;
        QColor ink;
        if (mode == QIcon::Disabled) {
            ink = QColor(QStringLiteral("#cbd5e1"));
        } else if (m_glyph == UiIconUtils::RowActionGlyph::Upload) {
            ink = active ? QColor(QStringLiteral("#111827")) : QColor(QStringLiteral("#6b7280"));
        } else {
            ink = active ? QColor(QStringLiteral("#1f2937")) : QColor(QStringLiteral("#9ca3af"));
        }

        if (m_glyph == UiIconUtils::RowActionGlyph::Upload) {
            painter->setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(8.0, 10.6);
            path.lineTo(8.0, 2.8);
            path.moveTo(4.7, 6.0);
            path.lineTo(8.0, 2.7);
            path.lineTo(11.3, 6.0);
            path.moveTo(3.0, 13.3);
            path.lineTo(13.0, 13.3);
            painter->drawPath(path);
        } else {
            painter->setPen(QPen(ink, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(QRectF(2.1, 2.1, 11.8, 11.8));

            QPainterPath q;
            q.moveTo(6.35, 6.25);
            q.cubicTo(6.35, 4.95, 7.15, 4.45, 8.10, 4.45);
            q.cubicTo(9.10, 4.45, 9.75, 5.05, 9.75, 5.95);
            q.cubicTo(9.75, 6.80, 9.10, 7.25, 8.45, 7.65);
            q.cubicTo(8.10, 7.88, 8.0, 8.15, 8.0, 8.80);
            painter->drawPath(q);

            painter->setPen(Qt::NoPen);
            painter->setBrush(ink);
            painter->drawEllipse(QPointF(8.0, 11.0), 0.78, 0.78);
        }

        painter->restore();
    }

private:
    UiIconUtils::RowActionGlyph m_glyph;
    bool m_hovered = false;
};

class RowActionHoverFilter final : public QObject
{
public:
    RowActionHoverFilter(QAbstractButton *button, UiIconUtils::RowActionGlyph glyph)
        : QObject(button)
        , m_button(button)
        , m_glyph(glyph)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_button) {
            switch (event->type()) {
            case QEvent::Enter:
                if (m_button->isEnabled()) {
                    m_button->setIcon(UiIconUtils::rowActionIcon(m_glyph, true));
                }
                break;
            case QEvent::Leave:
            case QEvent::Hide:
                m_button->setIcon(UiIconUtils::rowActionIcon(m_glyph, false));
                break;
            case QEvent::EnabledChange:
                m_button->setIcon(UiIconUtils::rowActionIcon(
                    m_glyph, m_button->isEnabled() && m_button->underMouse()));
                break;
            default:
                break;
            }
        }
        return false;
    }

private:
    QAbstractButton *m_button = nullptr;
    UiIconUtils::RowActionGlyph m_glyph;
};

} // namespace

namespace UiIconUtils {

QPixmap pixmap(const QString &resourcePath,
               const QSize &canvasSize,
               const QSize &contentSize,
               BoundsMode boundsMode,
               const QColor &tint,
               qreal opacity,
               qreal devicePixelRatio)
{
    static QHash<QString, QPixmap> cache;
    const QSize logicalContent = contentSize.isValid() ? contentSize : canvasSize;
    const qreal dpr = qMax<qreal>(1.0, devicePixelRatio);
    const QString key = cacheKey(resourcePath,
                                 canvasSize,
                                 logicalContent,
                                 boundsMode,
                                 tint,
                                 opacity,
                                 dpr);
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd()) {
        return cached.value();
    }

    const QImage source = preparedSource(resourcePath, boundsMode);
    if (source.isNull() || !canvasSize.isValid()) {
        return {};
    }

    const QSize rasterCanvas(qMax(1, qRound(canvasSize.width() * dpr)),
                             qMax(1, qRound(canvasSize.height() * dpr)));
    const QSize rasterContent(qMax(1, qRound(logicalContent.width() * dpr)),
                              qMax(1, qRound(logicalContent.height() * dpr)));
    const QSize scaledSize = source.size().scaled(rasterContent, Qt::KeepAspectRatio);
    const QRect targetRect(QPoint((rasterCanvas.width() - scaledSize.width()) / 2,
                                  (rasterCanvas.height() - scaledSize.height()) / 2),
                           scaledSize);

    QImage canvas(rasterCanvas, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setOpacity(qBound<qreal>(0.0, opacity, 1.0));
    painter.drawImage(targetRect, source);
    if (tint.isValid()) {
        painter.setOpacity(1.0);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(canvas.rect(), tint);
    }
    painter.end();

    QPixmap result = QPixmap::fromImage(canvas);
    result.setDevicePixelRatio(dpr);
    cache.insert(key, result);
    return result;
}

QIcon icon(const QString &resourcePath,
           const QSize &canvasSize,
           const QSize &contentSize,
           BoundsMode boundsMode,
           const QColor &tint)
{
    static QHash<QString, QIcon> cache;
    const QSize logicalContent = contentSize.isValid() ? contentSize : canvasSize;
    const QString key = cacheKey(resourcePath,
                                 canvasSize,
                                 logicalContent,
                                 boundsMode,
                                 tint,
                                 1.0,
                                 0.0);
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd()) {
        return cached.value();
    }

    QIcon result;
    const QPixmap layer = pixmap(resourcePath,
                                 canvasSize,
                                 logicalContent,
                                 boundsMode,
                                 tint,
                                 1.0,
                                 4.0);
    if (!layer.isNull()) {
        result.addPixmap(layer);
    }
    cache.insert(key, result);
    return result;
}

QIcon rowActionIcon(RowActionGlyph glyph, bool hovered)
{
    if (glyph == RowActionGlyph::Upload) {
        static const QIcon normalIcon(new RowActionIconEngine(RowActionGlyph::Upload, false));
        static const QIcon hoveredIcon(new RowActionIconEngine(RowActionGlyph::Upload, true));
        return hovered ? hoveredIcon : normalIcon;
    }
    static const QIcon normalIcon(new RowActionIconEngine(RowActionGlyph::Explain, false));
    static const QIcon hoveredIcon(new RowActionIconEngine(RowActionGlyph::Explain, true));
    return hovered ? hoveredIcon : normalIcon;
}

void applyRowActionIcon(QAbstractButton *button, RowActionGlyph glyph)
{
    if (!button) {
        return;
    }
    button->setIconSize(QSize(18, 18));
    button->setIcon(rowActionIcon(glyph, false));
    button->installEventFilter(new RowActionHoverFilter(button, glyph));
}

} // namespace UiIconUtils

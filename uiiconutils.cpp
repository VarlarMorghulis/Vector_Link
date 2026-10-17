#include "uiiconutils.h"

#include <QHash>
#include <QImage>
#include <QPainter>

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

} // namespace UiIconUtils

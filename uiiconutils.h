#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QString>

namespace UiIconUtils {

enum class BoundsMode
{
    Alpha,
    DarkPixels,
    NonWhite
};

QIcon icon(const QString &resourcePath,
           const QSize &canvasSize,
           const QSize &contentSize = {},
           BoundsMode boundsMode = BoundsMode::Alpha,
           const QColor &tint = {});

QPixmap pixmap(const QString &resourcePath,
               const QSize &canvasSize,
               const QSize &contentSize = {},
               BoundsMode boundsMode = BoundsMode::Alpha,
               const QColor &tint = {},
               qreal opacity = 1.0,
               qreal devicePixelRatio = 4.0);

} // namespace UiIconUtils

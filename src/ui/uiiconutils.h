#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QString>

class QAbstractButton;

namespace UiIconUtils {

enum class BoundsMode
{
    Alpha,
    DarkPixels,
    NonWhite
};

enum class RowActionGlyph
{
    Upload,
    Explain
};

QIcon icon(const QString &resourcePath,
           const QSize &canvasSize,
           const QSize &contentSize = {},
           BoundsMode boundsMode = BoundsMode::Alpha,
           const QColor &tint = {});

QIcon rowActionIcon(RowActionGlyph glyph, bool hovered = false);
void applyRowActionIcon(QAbstractButton *button, RowActionGlyph glyph);

QPixmap pixmap(const QString &resourcePath,
               const QSize &canvasSize,
               const QSize &contentSize = {},
               BoundsMode boundsMode = BoundsMode::Alpha,
               const QColor &tint = {},
               qreal opacity = 1.0,
               qreal devicePixelRatio = 4.0);

} // namespace UiIconUtils

#pragma once
#include "Scene.h"
#include <functional>

class QPainter;

namespace excalidraw {

// Draws what is visible and known; toPainter maps scene to painter coordinates.
// Images in neither the pictures nor the scene are grey.
void paintScene(QPainter &painter, const Scene &scene, const QTransform &toPainter, const Pictures &pictures = {});

// What shows at a point, or of lines within radius.
QColor colorAt(const Scene &scene, QPointF point, qreal radius, const Pictures &pictures = {});

// Fades the paint within bounds as a whole, so overlaps do not darken.
void paintSheet(QPainter &painter, const QRectF &bounds, qreal opacity, const std::function<void(QPainter &)> &paint);

// All the paint an element leaves, in scene coordinates.
QRectF paintedBounds(const Element &element);

} // namespace excalidraw

#pragma once
#include "Scene.h"
#include <functional>

class QPainter;

namespace excalidraw {

// Draws what is visible and known; toPainter maps scene to painter coordinates.
void paintScene(QPainter &painter, const Scene &scene, const QTransform &toPainter);

// Fades the paint within bounds as a whole, so overlaps do not darken.
void paintSheet(QPainter &painter, const QRectF &bounds, qreal opacity, const std::function<void(QPainter &)> &paint);

// All the paint an element leaves, in scene coordinates.
QRectF paintedBounds(const Element &element);

} // namespace excalidraw

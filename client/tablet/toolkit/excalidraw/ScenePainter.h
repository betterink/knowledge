#pragma once
#include "Scene.h"

class QPainter;

namespace excalidraw {

// Draws what is visible and known; toPainter maps scene to painter coordinates.
void paintScene(QPainter &painter, const Scene &scene, const QTransform &toPainter);

// All the paint an element leaves, in scene coordinates.
QRectF paintedBounds(const Element &element);

} // namespace excalidraw

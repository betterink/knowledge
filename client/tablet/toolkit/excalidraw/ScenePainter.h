#pragma once
#include "Scene.h"

class QPainter;

namespace excalidraw {

// Draws what is visible and known; toPainter maps scene to painter coordinates.
// Images in neither the pictures nor the scene are grey.
void paintScene(QPainter &painter, const Scene &scene, const QTransform &toPainter, const Pictures &pictures = {});

// All the paint an element leaves, in scene coordinates.
QRectF paintedBounds(const Element &element);

} // namespace excalidraw

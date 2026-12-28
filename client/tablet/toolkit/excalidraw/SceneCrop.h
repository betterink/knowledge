#pragma once
#include "Scene.h"

namespace excalidraw {

// What an image shows of a copy this large.
QRectF shownPart(const Element &image, QSizeF size);

// An image's unturned box, and its crop as stored.
struct Crop {
    QRectF box;
    QJsonValue json;
};

// Without edges, it moves the picture behind them instead.
Crop cropped(const Element &image, QSizeF original, Qt::Edges edges, QPointF by);

} // namespace excalidraw

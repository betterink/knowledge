#pragma once
#include "Scene.h"

namespace excalidraw {

// What an image shows of a copy this large.
QRectF shownPart(const Element &image, QSizeF size);

// The size of its picture's file, empty when not known.
QSizeF originalSize(const Element &image, const Pictures &pictures);

// The image with all of its picture, in place.
Element uncropped(const Element &image, QSizeF original);

// An image's unturned box, and its crop as stored.
struct Crop {
    QRectF box;
    QJsonValue json;
};

// Without edges, it moves the picture behind them instead.
Crop cropped(const Element &image, QSizeF original, Qt::Edges edges, QPointF by);

} // namespace excalidraw

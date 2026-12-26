#pragma once
#include <QtCore/QPointF>

// The part of its content that an item shows.
struct Viewport {
    // Item pixels per content unit.
    qreal zoom = 1;
    // The content point at the item's top left corner.
    QPointF offset;
};

// Keeps the content under the fingers of a PinchGesture there.
// A start outside the zoom limits may stay outside.
Viewport pinched(const Viewport &start, qreal scale, QPointF centre, QPointF translation, qreal minZoom, qreal maxZoom);

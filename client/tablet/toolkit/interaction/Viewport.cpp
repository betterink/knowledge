#include "Viewport.h"
#include <algorithm>

Viewport pinched(const Viewport &start, qreal scale, QPointF centre, QPointF translation, qreal minZoom,
                 qreal maxZoom) {
    const QPointF held = start.offset + (centre - translation) / start.zoom;
    const qreal zoom = std::clamp(start.zoom * scale, std::min(minZoom, start.zoom), std::max(maxZoom, start.zoom));
    return {zoom, held - centre / zoom};
}

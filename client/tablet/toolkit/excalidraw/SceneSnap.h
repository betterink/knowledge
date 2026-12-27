#pragma once
#include "SceneState.h"

namespace excalidraw {

// An edit as it lands on the scene's grid, if that is on.
Edit snapped(const SceneState &state, const Edit &edit);

// The corners, middles and centres that can line up during a move.
struct Snapping {
    QList<QPointF> moved, still;
    // How far apart they may be to snap.
    qreal reach = 0;
};
// Of a selection as it was, and of all else that shows.
Snapping snappingOf(const Scene &scene, const SceneState &held, const QRectF &shown, qreal reach);

struct Alignment {
    // What brings the selection in line.
    QPointF shift;
    // Each runs through all points in one line.
    QList<QList<QPointF>> guides;
};
// Of a selection that moved this far.
Alignment align(const Snapping &snapping, QPointF by);

} // namespace excalidraw

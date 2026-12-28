#pragma once
#include "SceneState.h"
#include <QtCore/QLineF>

namespace excalidraw {

// An edit as it lands on the scene's grid, if that is on.
Edit snapped(const SceneState &state, const Edit &edit);

// Between two shapes that lie side by side.
struct Gap {
    // As high as what both share.
    QRectF space;
    // The far sides of the two.
    qreal first, last;
};

// The corners, middles and centres that can line up during a move.
struct Snapping {
    QList<QPointF> moved, still;
    // How far apart they may be to snap.
    qreal reach = 0;
    // Around all that moves.
    QRectF box = {};
    // Those down have x and y swapped.
    QList<Gap> across = {}, down = {};
};
// Of a selection as it was, and of all else that shows.
Snapping snappingOf(const Scene &scene, const ElementIds &selection, const QRectF &shown, qreal reach);

// What a new shape can line up with.
struct Beside {
    // What brings its start in line.
    QPointF shift;
    QList<QPointF> still;
    qreal reach = 0;
};
Beside besideOf(const Scene &scene, QPointF start, const QRectF &shown, qreal reach);

struct Alignment {
    // What brings the selection in line.
    QPointF shift;
    // Each runs through all points in one line.
    QList<QList<QPointF>> guides;
    // Runs through each gap that is as wide as another.
    QList<QLineF> gaps = {};
};
// Of a selection that moved this far.
Alignment align(const Snapping &snapping, QPointF by);
// Of a box whose corners stay.
Alignment alignedAt(const QRectF &box, const QList<QPointF> &still);

} // namespace excalidraw

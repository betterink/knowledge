#pragma once
#include "Scene.h"
#include <optional>
#include <set>

namespace excalidraw {

// Where an elbow arrow starts or ends.
struct ElbowEnd {
    QPointF at;
    // The shape it is bound to, or nothing.
    std::optional<Element> shape = {};
    bool hasHead = false;
};

// Excalidraw's level and upright way between ends, around their shapes.
QList<QPointF> elbowRoute(const ElbowEnd &start, const ElbowEnd &end);

// A way with parts that its writer fixed.
struct FixedWay {
    QList<QPointF> points;
    // Whether Excalidraw added a part to leave that end's shape straight.
    bool isStartSpecial, isEndSpecial;
};

// Leads only the parts next to the ends anew, or gives nothing for slanted ways.
std::optional<FixedWay> elbowRouteAlong(FixedWay way, const ElbowEnd &start, const ElbowEnd &end);

// A way and which of its parts are fixed, counted by their last point.
struct PartedWay {
    QList<QPointF> points;
    std::set<qsizetype> fixed;
};

// Moves a part sideways to a point and fixes it; an end beside it keeps its place.
PartedWay withPartAt(const PartedWay &way, qsizetype index, QPointF to, const ElbowEnd &start, const ElbowEnd &end);
// Frees a fixed part and leads the way there anew.
PartedWay withPartFree(const PartedWay &way, qsizetype index, const ElbowEnd &start, const ElbowEnd &end);

} // namespace excalidraw

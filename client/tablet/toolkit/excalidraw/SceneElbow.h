#pragma once
#include "Scene.h"
#include <optional>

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

} // namespace excalidraw

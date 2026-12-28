#pragma once
#include "Scene.h"

namespace excalidraw {

// Whether a point lies near a shape's outline, or anywhere on a solid fill.
// Reach is how far beside the outline the pen may land.
bool isOn(const Element &shape, QPointF point, qreal reach);

// The topmost shape an arrow that ends there binds to, or nothing.
std::optional<Element> bindableAt(const QList<Element> &visible, QPointF end, qreal reach);
// The same for an elbow arrow, which also binds anywhere inside a shape.
std::optional<Element> elbowBindableAt(const QList<Element> &visible, QPointF end, qreal reach);

// Excalidraw's record of an arrow that comes from one point and ends at another, on the shape.
QJsonObject bindingTo(const Element &shape, QPointF from, QPointF end);

// Excalidraw's record of an elbow arrow that ends near a point beside or on the shape.
QJsonObject elbowBindingTo(const Element &shape, QPointF end);

// Where on its shape an elbow arrow's binding holds the end.
QPointF boundPoint(const Element &shape, const QJsonValue &elbowBinding);

} // namespace excalidraw

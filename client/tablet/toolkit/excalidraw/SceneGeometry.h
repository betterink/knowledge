#pragma once
#include "Scene.h"

namespace excalidraw {

// Whether the path passes within radius of an element's paint.
bool touches(const Element &element, const QList<QPointF> &path, qreal radius);

// Whether a loop crosses an element's outline or goes around it.
bool encircles(QList<QPointF> loop, const Element &element);

QPointF cornerOf(const QRectF &box, Qt::Corner corner);

// Adds the labels, labelled shapes and groups that belong with these.
ElementIds withCompanions(const QList<Element> &visible, ElementIds ids);

} // namespace excalidraw

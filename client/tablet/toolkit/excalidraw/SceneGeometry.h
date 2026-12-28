#pragma once
#include "Scene.h"

namespace excalidraw {

// Whether the path passes within radius of an element's paint.
bool touches(const Element &element, const QList<QPointF> &path, qreal radius);

// How far a point lies from an element's outline.
qreal distanceTo(const Element &element, QPointF point);

// Whether a loop crosses an element's outline or goes around it.
bool encircles(QList<QPointF> loop, const Element &element);

QPointF cornerOf(const QRectF &box, Qt::Corner corner);
// The corner between two edges, or the middle of one.
QPointF placeOf(const QRectF &box, Qt::Edges edges);

// Around all of these as they show, without the names of frames.
QRectF boundsOf(const QList<Element> &together);

QTransform scaleAbout(QPointF point, qreal x, qreal y);
// Takes one box to another.
QTransform between(const QRectF &from, const QRectF &to);
// The scale of a side whose end is pulled, which stops one unit before the other.
qreal clampedScale(qreal side, qreal scale);

// Those of the elements with these ids.
QList<Element> among(const QList<Element> &elements, const ElementIds &ids);

// Adds the labels, labelled shapes and groups that belong with these.
ElementIds withCompanions(const QList<Element> &visible, ElementIds ids);

// Adds the contents of the frames among these.
ElementIds withFrameContents(const QList<Element> &visible, ElementIds ids);

// The frame that elements belong to as one by where they lie, or empty.
QString frameAround(const QList<Element> &frames, const QList<Element> &together);

} // namespace excalidraw

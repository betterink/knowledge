#include "SceneGeometry.h"
#include <QtCore/QJsonArray>
#include <QtCore/QLineF>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace excalidraw {
namespace {

qreal distance(QPointF point, const QLineF &line) {
    const QPointF along = line.p2() - line.p1();
    const qreal squared = QPointF::dotProduct(along, along);
    const qreal at = squared > 0 ? QPointF::dotProduct(point - line.p1(), along) / squared : 0;
    return QLineF(point, line.pointAt(std::clamp(at, 0., 1.))).length();
}

qreal distance(const QLineF &a, const QLineF &b) {
    if (a.intersects(b, nullptr) == QLineF::BoundedIntersection) return 0;
    return std::min({distance(a.p1(), b), distance(a.p2(), b), distance(b.p1(), a), distance(b.p2(), a)});
}

// The lines between points; a lone point is a line to itself.
QList<QLineF> linesOf(const QList<QPointF> &points) {
    QList<QLineF> lines;
    for (qsizetype i = 0; i < points.size(); ++i)
        if (i > 0 || points.size() == 1) lines.append({points[std::max<qsizetype>(i - 1, 0)], points[i]});
    return lines;
}

bool passes(const QList<QPointF> &path, const QPainterPath &outline, qreal reach) {
    const QRectF near = QPolygonF(path).boundingRect().adjusted(-reach, -reach, reach, reach);
    QList<QLineF> lines;
    for (const QPolygonF &part : outline.toSubpathPolygons())
        lines += linesOf(part);
    const QList<QLineF> steps = linesOf(path);
    return std::any_of(lines.begin(), lines.end(), [&](const QLineF &line) {
        const QRectF box = QRectF(line.p1(), line.p2()).normalized();
        if (box.right() < near.left() || box.left() > near.right() || box.bottom() < near.top()
            || box.top() > near.bottom())
            return false;
        return std::any_of(steps.begin(), steps.end(),
                           [&](const QLineF &step) { return distance(step, line) <= reach; });
    });
}

} // namespace

bool touches(const Element &element, const QList<QPointF> &path, qreal radius) {
    const QPainterPath outline = element.outline();
    const bool solid =
        element.isFilled() || element.type() == ElementType::Text || element.type() == ElementType::Image;
    if (solid && std::any_of(path.begin(), path.end(), [&](QPointF point) { return outline.contains(point); }))
        return true;
    // Ink is about six stroke widths wide.
    const qreal half = element.strokeWidth() * (element.type() == ElementType::Freedraw ? 3 : 0.5);
    return passes(path, outline, radius + half);
}

qreal distanceTo(const Element &element, QPointF point) {
    qreal nearest = std::numeric_limits<qreal>::infinity();
    for (const QPolygonF &part : element.outline().toSubpathPolygons())
        for (const QLineF &line : linesOf(part))
            nearest = std::min(nearest, distance(point, line));
    return nearest;
}

bool encircles(QList<QPointF> loop, const Element &element) {
    if (loop.isEmpty()) return false;
    loop.append(loop.first());
    const QPainterPath outline = element.outline();
    return passes(loop, outline, 0) || QPolygonF(loop).containsPoint(outline.currentPosition(), Qt::WindingFill);
}

QPointF cornerOf(const QRectF &box, Qt::Corner corner) {
    const bool isRight = corner == Qt::TopRightCorner || corner == Qt::BottomRightCorner;
    const bool isBottom = corner == Qt::BottomLeftCorner || corner == Qt::BottomRightCorner;
    return {isRight ? box.right() : box.left(), isBottom ? box.bottom() : box.top()};
}

QPointF placeOf(const QRectF &box, Qt::Edges edges) {
    const QPointF centre = box.center();
    return {edges & Qt::LeftEdge    ? box.left()
            : edges & Qt::RightEdge ? box.right()
                                    : centre.x(),
            edges & Qt::TopEdge      ? box.top()
            : edges & Qt::BottomEdge ? box.bottom()
                                     : centre.y()};
}

QRectF boundsOf(const QList<Element> &together) {
    QPolygonF corners;
    for (const Element &element : together) {
        const QRectF bounds = element.bounds();
        corners << bounds.topLeft() << bounds.bottomRight();
    }
    return corners.boundingRect();
}

QTransform scaleAbout(QPointF point, qreal x, qreal y) {
    return QTransform::fromTranslate(point.x(), point.y()).scale(x, y).translate(-point.x(), -point.y());
}

QTransform between(const QRectF &from, const QRectF &to) {
    return QTransform::fromTranslate(to.x(), to.y())
        .scale(to.width() / from.width(), to.height() / from.height())
        .translate(-from.x(), -from.y());
}

qreal clampedScale(qreal side, qreal scale) { return side == 0 ? 1 : std::max(scale, 1 / std::abs(side)); }

QList<Element> among(const QList<Element> &elements, const ElementIds &ids) {
    QList<Element> chosen;
    std::copy_if(elements.begin(), elements.end(), std::back_inserter(chosen),
                 [&](const Element &element) { return ids.count(element.id()) > 0; });
    return chosen;
}

ElementIds withCompanions(const QList<Element> &visible, ElementIds ids) {
    std::set<QString> groups;
    for (size_t known = 0; known != ids.size() + groups.size();) {
        known = ids.size() + groups.size();
        for (const Element &element : visible) {
            const QString container = element.containerId(), group = element.groupId();
            if (ids.count(container) || groups.count(group)) ids.insert(element.id());
            if (!ids.count(element.id())) continue;
            if (!container.isEmpty()) ids.insert(container);
            if (!group.isEmpty()) groups.insert(group);
        }
    }
    return ids;
}

ElementIds withFrameContents(const QList<Element> &visible, ElementIds ids) {
    const ElementIds frames = ids;
    for (const Element &element : visible)
        if (frames.count(element.frameId())) ids.insert(element.id());
    return withCompanions(visible, ids);
}

QString frameAround(const QList<Element> &frames, const QList<Element> &together) {
    QList<QRectF> bounds;
    // Level lines have no height, and such rectangles meet nothing.
    for (const Element &element : together)
        bounds << element.bounds().adjusted(-0.5, -0.5, 0.5, 0.5);
    QString around;
    for (const Element &frame : frames) {
        const QRectF box = frame.box();
        for (qsizetype i = 0; i < together.size(); ++i)
            if (together[i].frameId() == frame.id() && box.intersects(bounds[i])) return frame.id();
        if (std::all_of(bounds.begin(), bounds.end(), [&](const QRectF &each) { return box.contains(each); }))
            around = frame.id();
    }
    return around;
}

} // namespace excalidraw

#include "InkGeometry.h"
#include <algorithm>
#include <limits>

namespace {

qreal distanceSquared(QPointF point, QPointF start, QPointF end) {
    const QPointF d = end - start;
    const qreal length = QPointF::dotProduct(d, d);
    const qreal t = length != 0 ? std::clamp(QPointF::dotProduct(point - start, d) / length, 0.0, 1.0) : 0.0;
    const QPointF gap = point - start - t * d;
    return QPointF::dotProduct(gap, gap);
}

bool intersects(QPointF a, QPointF b, QPointF c, QPointF d) {
    const QPointF ab = b - a;
    const QPointF cd = d - c;
    const qreal cross = ab.x() * cd.y() - ab.y() * cd.x();
    if (cross == 0) return false;
    const QPointF ac = c - a;
    const qreal t = (ac.x() * cd.y() - ac.y() * cd.x()) / cross;
    const qreal u = (ac.x() * ab.y() - ac.y() * ab.x()) / cross;
    return t >= 0 && t <= 1 && u >= 0 && u <= 1;
}

} // namespace

namespace geometry {

bool insidePolygon(QPointF point, const QList<QPointF> &polygon) {
    bool inside = false;
    for (qsizetype i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const QPointF a = polygon[i];
        const QPointF b = polygon[j];
        if ((a.y() > point.y()) != (b.y() > point.y())
            && point.x() < a.x() + (b.x() - a.x()) * (point.y() - a.y()) / (b.y() - a.y()))
            inside = !inside;
    }
    return inside;
}

std::optional<Anchor> anchor(QPointF point, const QList<Block> &blocks) {
    std::optional<Anchor> closest;
    qreal distance = std::numeric_limits<qreal>::infinity();
    for (const Block &block : blocks) {
        const qreal gap = std::max({block.rect.top() - point.y(), point.y() - block.rect.bottom(), 0.0});
        if (gap < distance) {
            closest = Anchor{block.id, point - block.rect.topLeft()};
            distance = gap;
        }
    }
    return closest;
}

bool hits(const QList<QPointF> &eraser, const QList<QPointF> &path, qreal radius) {
    const qreal radiusSquared = radius * radius;
    for (qsizetype i = 0; i < eraser.size(); ++i) {
        const QPointF a = eraser[std::max<qsizetype>(0, i - 1)];
        const QPointF b = eraser[i];
        for (qsizetype j = 0; j < path.size(); ++j) {
            const QPointF c = path[std::max<qsizetype>(0, j - 1)];
            const QPointF d = path[j];
            if (intersects(a, b, c, d)
                || std::min({distanceSquared(a, c, d), distanceSquared(b, c, d), distanceSquared(c, a, b),
                             distanceSquared(d, a, b)})
                       <= radiusSquared)
                return true;
        }
    }
    return false;
}

QList<QList<InkPoint>> strokePaths(const Stroke &stroke, const QHash<QString, QRectF> &bounds) {
    QList<QList<InkPoint>> paths;
    bool open = false;
    for (qsizetype i = 0; i < stroke.points.size(); ++i) {
        const std::optional<Anchor> anchor = stroke.anchors.value(i);
        const auto rect = anchor ? bounds.find(anchor->id) : bounds.end();
        if (anchor && rect == bounds.end()) {
            open = false;
            continue;
        }
        if (!open) paths.emplaceBack();
        open = true;
        const InkPoint &point = stroke.points[i];
        paths.last().append(anchor ? InkPoint{rect->topLeft() + anchor->offset, point.pressure} : point);
    }
    return paths;
}

} // namespace geometry

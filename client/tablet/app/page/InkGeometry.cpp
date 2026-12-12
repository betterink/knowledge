#include "InkGeometry.h"
#include <algorithm>
#include <iterator>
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

QPointF toPoint(const QVariant &value) {
    const QVariantMap map = value.toMap();
    return {map.value("x").toDouble(), map.value("y").toDouble()};
}

QList<QPointF> toPoints(const QVariantList &values) {
    QList<QPointF> points;
    points.reserve(values.size());
    std::transform(values.begin(), values.end(), std::back_inserter(points), toPoint);
    return points;
}

geometry::Block toBlock(const QVariant &value) {
    const QVariantMap map = value.toMap();
    return {map.value("id").toString(),
            {map.value("x").toDouble(), map.value("y").toDouble(), map.value("width").toDouble(),
             map.value("height").toDouble()}};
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

} // namespace geometry

bool InkGeometry::insidePolygon(const QVariantMap &point, const QVariantList &polygon) const {
    return geometry::insidePolygon(toPoint(point), toPoints(polygon));
}

QVariantList InkGeometry::anchorPoints(const QVariantList &points, const QVariantList &blocks) const {
    QList<geometry::Block> typed;
    typed.reserve(blocks.size());
    std::transform(blocks.begin(), blocks.end(), std::back_inserter(typed), toBlock);
    QVariantList anchors;
    anchors.reserve(points.size());
    std::transform(points.begin(), points.end(), std::back_inserter(anchors), [&typed](const QVariant &point) {
        const auto found = geometry::anchor(toPoint(point), typed);
        return found ? QVariant(QVariantMap{{"id", found->id}, {"x", found->offset.x()}, {"y", found->offset.y()}})
                     : QVariant::fromValue(nullptr);
    });
    return anchors;
}

bool InkGeometry::hits(const QVariantList &eraser, const QVariantList &path, qreal radius) const {
    return geometry::hits(toPoints(eraser), toPoints(path), radius);
}

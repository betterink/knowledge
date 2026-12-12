#include "InkGeometry.h"
#include "TestSupport.h"

namespace {

const QList<QPointF> square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
const QList<geometry::Block> column = {{"a", {0, 0, 100, 20}}, {"b", {0, 40, 100, 20}}, {"c", {0, 40, 50, 20}}};

void polygon() {
    check(geometry::insidePolygon({5, 5}, square), "a point inside a square is inside");
    check(!geometry::insidePolygon({15, 5}, square), "a point right of a square is outside");
    check(!geometry::insidePolygon({5, -1}, square), "a point above a square is outside");
    check(!geometry::insidePolygon({5, 5}, {}), "nothing is inside an empty polygon");
}

void anchors() {
    const auto inside = geometry::anchor({30, 10}, column);
    check(inside && inside->id == "a" && inside->offset == QPointF(30, 10), "a point anchors to the block it is in");
    const auto between = geometry::anchor({30, 35}, column);
    check(between && between->id == "b" && between->offset == QPointF(30, -5),
          "a point between blocks anchors to the nearer one");
    const auto tie = geometry::anchor({30, 50}, column);
    check(tie && tie->id == "b", "the first of equally near blocks wins");
    check(!geometry::anchor({30, 10}, {}), "no blocks gives no anchor");
}

void erasing() {
    const QList<QPointF> stroke = {{0, 0}, {100, 0}};
    check(geometry::hits({{50, -10}, {50, 10}}, stroke, 1), "an eraser crossing a stroke hits it");
    check(geometry::hits({{50, 5}}, stroke, 6), "an eraser tap within the radius hits");
    check(!geometry::hits({{50, 5}}, stroke, 4), "an eraser tap beyond the radius misses");
    check(!geometry::hits({{0, 20}, {100, 20}}, stroke, 10), "a parallel eraser beyond the radius misses");
    check(geometry::hits({{100, 3}}, {{100, 0}}, 3), "a one-point stroke is hit at the radius");
    check(!geometry::hits({}, stroke, 10), "an empty eraser hits nothing");
}

void qml() {
    const InkGeometry ink;
    const QVariantMap center{{"x", 5}, {"y", 5}};
    const QVariantList polygon{QVariantMap{{"x", 0}, {"y", 0}}, QVariantMap{{"x", 10}, {"y", 0}},
                               QVariantMap{{"x", 10}, {"y", 10}}, QVariantMap{{"x", 0}, {"y", 10}}};
    check(ink.insidePolygon(center, polygon), "QML points convert to a polygon");
    const QVariantList blocks{QVariantMap{{"id", "a"}, {"x", 0}, {"y", 0}, {"width", 100}, {"height", 20}}};
    const QVariantList anchored = ink.anchorPoints({QVariantMap{{"x", 30}, {"y", 10}, {"pressure", 0.5}}}, blocks);
    check(anchored.size() == 1 && anchored[0].toMap() == QVariantMap{{"id", "a"}, {"x", 30.0}, {"y", 10.0}},
          "anchorPoints gives {id, x, y} per point");
    const QVariantList unanchored = ink.anchorPoints({center}, {});
    check(unanchored.size() == 1 && unanchored[0].metaType() == QMetaType::fromType<std::nullptr_t>(),
          "a point with no block anchors to null");
    check(ink.hits({center}, polygon, 5) && !ink.hits({center}, polygon, 4),
          "QML hits converts both paths and keeps the radius");
}

} // namespace

int main() {
    polygon();
    anchors();
    erasing();
    qml();
    return failures == 0 ? 0 : 1;
}

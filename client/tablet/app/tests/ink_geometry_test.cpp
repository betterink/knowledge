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

void paths() {
    const geometry::Stroke stroke{"s",
                                  {{{1, 1}, 0.5}, {{2, 2}, 0.4}, {{3, 3}, 0.3}, {{4, 4}, 0.2}},
                                  {geometry::Anchor{"a", {1, 1}}, geometry::Anchor{"gone", {0, 0}}, std::nullopt}};
    const auto drawn = geometry::strokePaths(stroke, {{"a", QRectF(10, 20, 50, 50)}});
    check(drawn.size() == 2 && drawn[0].size() == 1 && drawn[1].size() == 2,
          "a point whose block is not laid out splits the path");
    check(drawn.value(0).value(0).at == QPointF(11, 21) && drawn.value(0).value(0).pressure == 0.5,
          "an anchored point moves with its block and keeps its pressure");
    check(drawn.value(1).value(0).at == QPointF(3, 3) && drawn.value(1).value(1).at == QPointF(4, 4),
          "unanchored points draw where they were captured");
    check(geometry::strokePaths({"e", {}, {}}, {}).isEmpty(), "an empty stroke draws nothing");
}

} // namespace

int main() {
    polygon();
    anchors();
    erasing();
    paths();
    return failures == 0 ? 0 : 1;
}

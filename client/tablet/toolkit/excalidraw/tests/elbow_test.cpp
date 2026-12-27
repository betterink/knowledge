#include "SceneElbow.h"
#include "SceneGeometry.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QLineF>
#include <algorithm>
#include <cmath>

using namespace excalidraw;

namespace {

Element shape(const char *type, QRectF box, qreal angle = 0) {
    return {{{"type", type},
             {"x", box.x()},
             {"y", box.y()},
             {"width", box.width()},
             {"height", box.height()},
             {"angle", angle}}};
}

const Element from = shape("rectangle", {100, 100, 200, 100});
const Element to = shape("rectangle", {500, 300, 200, 100});
const Element beside = shape("rectangle", {500, 100, 200, 100});

bool isWay(const ElbowEnd &start, const ElbowEnd &end, const QList<QPointF> &expected) {
    const QList<QPointF> way = elbowRoute(start, end);
    return std::equal(way.begin(), way.end(), expected.begin(), expected.end(),
                      [](QPointF a, QPointF b) { return QLineF(a, b).length() < 0.1; });
}

// The points are those of Excalidraw 0.18.1.
void free() {
    check(isWay({{0, 0}}, {{100, 50}}, {{0, 0}, {50, 0}, {50, 50}, {100, 50}}), "a wide arrow turns halfway across");
    check(isWay({{0, 0}}, {{50, 100}}, {{0, 0}, {0, 50}, {50, 50}, {50, 100}}), "a high one turns halfway down");
    check(isWay({{0, 0}}, {{100, 0}}, {{0, 0}, {100, 0}}), "a level one does not turn");
    check(isWay({{305, 150}, from}, {{0, 400}, {}, true}, {{305, 150}, {340, 150}, {340, 400}, {0, 400}}),
          "one that starts on a shape leaves it straight");
}

void bound() {
    const ElbowEnd right{{305, 150}, from};
    check(isWay(right, {{495, 150}, beside, true}, {{305, 150}, {495, 150}}), "shapes side by side need no turn");
    check(isWay(right, {{495, 350}, to, true}, {{305, 150}, {400, 150}, {400, 350}, {495, 350}}),
          "between sides that face each other the arrow turns halfway");
    check(isWay({{200, 205}, from}, {{495, 350}, to, true}, {{200, 205}, {200, 350}, {495, 350}}),
          "it turns once between a lower side and a left one");
    check(isWay(right, {{705, 350}, to, true}, {{305, 150}, {740, 150}, {740, 350}, {705, 350}}),
          "it goes around a shape to its far side");
    check(isWay({{95, 160}, from}, {{705, 160}, beside, true},
                {{95, 160}, {60, 160}, {60, 241}, {740, 241}, {740, 160}, {705, 160}}),
          "and around both between far sides");
    check(isWay(right, {{200, 95}, from, true}, {{305, 150}, {347, 150}, {347, 53}, {200, 53}, {200, 95}}),
          "it goes around a corner of the one shape that both ends are on");
}

void near() {
    check(isWay({{305, 150}, from}, {{335, 230}, shape("rectangle", {340, 180, 200, 100}), true},
                {{305, 150}, {347, 150}, {347, 190}, {293, 190}, {293, 230}, {335, 230}}),
          "between shapes that nearly touch the arrow still leaves and enters straight");
    check(isWay({{535, 710}, shape("ellipse", {360, 560, 170, 300})},
                {{715, 710}, shape("rectangle", {540, 560, 170, 300})}, {{535, 710}, {715, 710}}),
          "with no way around, it goes straight through");
}

void others() {
    check(isWay({{200, 205}, shape("ellipse", {100, 100, 200, 100})},
                {{600, 295}, shape("ellipse", {500, 300, 200, 100}), true},
                {{200, 205}, {200, 250}, {600, 250}, {600, 295}}),
          "ellipses are gone around like boxes");
    check(isWay({{255, 150}, shape("rectangle", {100, 100, 200, 100}, M_PI_2)}, {{495, 350}, to, true},
                {{255, 150}, {375, 150}, {375, 350}, {495, 350}}),
          "a turned shape is gone around where it lies");
    check(isWay({{305, 150}, shape("diamond", {100, 100, 200, 100})}, {{495, 350}, to, true},
                {{305, 150}, {400, 150}, {400, 350}, {495, 350}}),
          "a diamond is left at a corner like a side");
}

// Excalidraw only keeps saved ways without a slanted part.
void everywhere() {
    const Element shapes[] = {from, to, beside, shape("ellipse", {260, 160, 120, 90}, 0.5),
                              shape("diamond", {100, 400, 90, 200})};
    QList<ElbowEnd> ends{{{0, 0}}, {{303, 152}}, {{498, 152}, {}, true}};
    for (const Element &each : shapes)
        for (const qreal part : {0., 0.2, 0.5, 0.75}) {
            const QRectF box = each.box();
            const QTransform turned = each.rotation();
            ends.append({turned.map(QPointF(box.x() + part * box.width(), box.y() - 5)), each});
            ends.append({turned.map(QPointF(box.right() + 5, box.y() + part * box.height())), each, true});
        }
    bool isLevelOrUpright = true, isBetweenEnds = true;
    for (const ElbowEnd &start : ends)
        for (const ElbowEnd &end : ends) {
            const QList<QPointF> way = elbowRoute(start, end);
            isBetweenEnds &= way.size() > 1 && way.first() == start.at && way.last() == end.at;
            for (qsizetype i = 1; i < way.size(); ++i) {
                const QPointF by = way[i] - way[i - 1];
                isLevelOrUpright &= std::min(std::abs(by.x()), std::abs(by.y())) <= 1;
            }
        }
    check(isLevelOrUpright, "every part of a way is level or upright");
    check(isBetweenEnds, "and every way joins its ends");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    free();
    bound();
    near();
    others();
    everywhere();
    return failures ? 1 : 0;
}

#include "SceneBinding.h"
#include "SceneElbow.h"
#include "SceneFixtures.h"
#include "SceneGeometry.h"
#include "SceneState.h"
#include "TestApplication.h"
#include <QtCore/QJsonArray>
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

bool isNear(const QList<QPointF> &way, const QList<QPointF> &expected) {
    return std::equal(way.begin(), way.end(), expected.begin(), expected.end(),
                      [](QPointF a, QPointF b) { return QLineF(a, b).length() < 0.1; });
}

bool isWay(const ElbowEnd &start, const ElbowEnd &end, const QList<QPointF> &expected) {
    return isNear(elbowRoute(start, end), expected);
}

bool isLevelOrUpright(const QList<QPointF> &way) {
    for (qsizetype i = 1; i < way.size(); ++i)
        if (const QPointF by = way[i] - way[i - 1]; std::min(std::abs(by.x()), std::abs(by.y())) > 1) return false;
    return true;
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
    bool isStraight = true, isBetweenEnds = true;
    for (const ElbowEnd &start : ends)
        for (const ElbowEnd &end : ends) {
            const QList<QPointF> way = elbowRoute(start, end);
            isBetweenEnds &= way.size() > 1 && way.first() == start.at && way.last() == end.at;
            isStraight &= isLevelOrUpright(way);
        }
    check(isStraight, "every part of a way is level or upright");
    check(isBetweenEnds, "and every way joins its ends");
}

// An arrow as Excalidraw 0.18.1 saves it, from a box to a ring, and a diamond.
SceneState drawing(const ElementIds &selection) {
    const Scene scene = parseScene(R"({"elements": [
        {"id": "Boxx", "type": "rectangle", "x": 100, "y": 100, "width": 200, "height": 100,
         "boundElements": [{"id": "Elbo", "type": "arrow"}]},
        {"id": "Elbo", "type": "arrow", "x": 305, "y": 150.01, "width": 190, "height": 200, "angle": 0, "elbowed": true,
         "points": [[0, 0], [95, 0], [95, 200], [190, 200]], "startArrowhead": null, "endArrowhead": "arrow",
         "startBinding": {"elementId": "Boxx", "focus": 0, "gap": 0, "fixedPoint": [1.025, 0.5001]},
         "endBinding": {"elementId": "Ring", "focus": 0, "gap": 0, "fixedPoint": [-0.025, 0.5001]},
         "fixedSegments": null, "startIsSpecial": null, "endIsSpecial": null},
        {"id": "Ring", "type": "ellipse", "x": 500, "y": 300, "width": 200, "height": 100,
         "boundElements": [{"id": "Elbo", "type": "arrow"}]},
        {"id": "Dmnd", "type": "diamond", "x": 100, "y": 600, "width": 200, "height": 100}]})")
                            .value();
    return {scene, {}, {}, selection};
}

QList<QPointF> points(const SceneState &state) { return find(state, "Elbo").points(); }

QJsonValue binding(const SceneState &state, const char *end) { return find(state, "Elbo").json.value(end); }

void following() {
    const SceneState start = drawing({"Ring"}), moved = act(start, MoveSelection{100, 100});
    check(isNear(points(moved), {{305, 150}, {450, 150}, {450, 450}, {595, 450}}),
          "an arrow is led anew when a shape at its end moves");
    check(binding(moved, "startBinding") == binding(start, "startBinding")
              && binding(moved, "endBinding") == binding(start, "endBinding")
              && find(moved, "Elbo").style("arrowType") == "elbow" && moved.undo.size() == 1,
          "it stays an elbow arrow at the same spots, in one step");
    check(isNear(points(act(drawing({"Boxx"}), ResizeSelection{Qt::TopLeftCorner, 0.5, 2})),
                 {{205, 200}, {350, 200}, {350, 350}, {495, 350}}),
          "so it is when a shape is resized, at the same distance from it");
    check(isNear(points(act(drawing({"Boxx", "Elbo", "Ring"}), MoveSelection{10, 20})),
                 {{315, 170}, {410, 170}, {410, 370}, {505, 370}}),
          "moved with both shapes it keeps its way");
    check(isNear(points(act(drawing({"Elbo"}), MoveSelection{10, 20})), points(start)), "moved alone it stays bound");
    SceneState named = drawing({"Elbo", "Name"});
    named.scene.elements.append({{{"id", "Name"},
                                  {"type", "text"},
                                  {"containerId", "Elbo"},
                                  {"x", 322.8},
                                  {"y", 140},
                                  {"width", 40},
                                  {"height", 20},
                                  {"fontSize", 16},
                                  {"text", "ref"},
                                  {"originalText", "ref"},
                                  {"labelPosition", 0.1}}});
    check(find(act(named, MoveSelection{60, 80}), "Name").box() == find(named, "Name").box(),
          "and so does the label along it");
    named.scene.elements[1].json["endBinding"] = QJsonValue::Null;
    check(isNear({find(act(named, MoveSelection{60, 80}), "Name").box().center()}, {{357.4, 150}}),
          "which goes along when a free end moves");
    const SceneState turned = act(drawing({"Boxx", "Elbo", "Ring"}), RotateSelection{0.5});
    check(isLevelOrUpright(points(turned)) && find(turned, "Elbo").angle() == 0
              && binding(turned, "endBinding") == binding(start, "endBinding"),
          "no part is slanted when it turns with its shapes");
    const SceneState beside = act(drawing({"Boxx", "Elbo"}), RotateSelection{0.5});
    check(isLevelOrUpright(points(beside)) && isNear({points(beside).last()}, {{495, 350}}),
          "nor when one of them stays, which still holds it");
    SceneState old = start;
    old.scene.elements[1].json["endBinding"] = QJsonObject{{"elementId", "Ring"}, {"focus", 0}, {"gap", 5}};
    check(binding(act(old, MoveSelection{100, 100}), "endBinding")["fixedPoint"].isArray()
              && isNear(points(act(old, MoveSelection{100, 100})), points(moved)),
          "a binding without a spot gets the one it is at");
}

void dragging() {
    const SceneState start = drawing({"Elbo"});
    const auto to = [&](QPointF at) { return act(start, MovePoint{3, at}); };
    const auto spot = [&](QPointF at) {
        const QJsonValue share = binding(to(at), "endBinding")["fixedPoint"];
        return QPointF(share[0].toDouble(), share[1].toDouble());
    };
    const SceneState free = to({700, 550});
    check(isNear(points(free), {{305, 150}, {700, 150}, {700, 550}}) && binding(free, "endBinding").isNull()
              && find(free, "Ring").json["boundElements"].toArray().isEmpty(),
          "an end dragged off its shape lets go, and the arrow is led there");
    const SceneState bound = to({200, 590});
    check(isNear(points(bound), {{305, 150}, {340, 150}, {340, 400}, {200, 400}, {200, 595}})
              && binding(bound, "endBinding")["elementId"] == "Dmnd"
              && find(bound, "Dmnd").json["boundElements"].toArray().size() == 1,
          "one dragged to another shape binds there");
    check(isNear({spot({200, 640})}, {{0.5, -0.05}}) && isNear({spot({120, 655})}, {{-0.025, 0.5}}),
          "deep inside a shape or near the middle of a side, it goes to that middle");
    check(isNear({spot({145, 620})}, {{0.24, 0.21}}), "elsewhere it stays, just outside the outline");
    check(act(start, MovePoint{1, {0, 0}}) == start && act(start, MovePoint{1, {0, 0}, true}) == start
              && !act(start, SelectPoint{1}).point,
          "its other points are not the writer's to move");
}

// Excalidraw 0.18.1 gives the same points and marks.
void fixing() {
    SceneState start = drawing({"Ring"});
    QJsonObject &json = start.scene.elements[1].json;
    json["points"] = QJsonArray{QJsonArray{0, 0}, QJsonArray{145, 0}, QJsonArray{145, 200}, QJsonArray{190, 200}};
    json["fixedSegments"] =
        QJsonArray{QJsonObject{{"index", 2}, {"start", json["points"][1]}, {"end", json["points"][2]}}};
    const auto fixed = [](const SceneState &state) { return find(state, "Elbo").json.value("fixedSegments"); };
    const auto isFixedAt = [&](const SceneState &state, int index) {
        const QJsonValue points = find(state, "Elbo").json["points"];
        return fixed(state)
               == QJsonArray{QJsonObject{{"index", index}, {"start", points[index - 1]}, {"end", points[index]}}};
    };
    const SceneState moved = act(start, MoveSelection{40, 100});
    check(isNear(points(moved), {{305, 150}, {450, 150}, {450, 450}, {535, 450}}) && isFixedAt(moved, 2),
          "a part that was fixed by hand stays, however the ends move");
    start.selection = {"Elbo", "Ring"};
    check(points(act(start, MoveSelection{40, 100})) == points(moved), "also when the arrow is selected too");
    start.selection = {"Elbo"};
    check(act(start, MoveSelection{40, 100}) == start, "an arrow between shapes that stay does not move");
    const SceneState below = act(start, MovePoint{0, {200, 206}});
    check(isNear(points(below), {{200, 205}, {200, 245}, {450, 245}, {450, 350}, {495, 350}}) && isFixedAt(below, 3)
              && find(below, "Elbo").json["startIsSpecial"] == true,
          "one more part leads to it when the arrow leaves its shape along it");
    const SceneState back = act(below, MovePoint{0, {306, 150}});
    check(isNear(points(back), points(start)) && isFixedAt(back, 2)
              && find(back, "Elbo").json["startIsSpecial"] == false,
          "and goes when it no longer does");
    start.selection = {"Boxx", "Elbo", "Ring"};
    const SceneState flipped = act(start, FlipSelection{Qt::Horizontal});
    check(isNear(points(flipped), {{495, 150}, {350, 150}, {350, 350}, {305, 350}}) && isFixedAt(flipped, 2),
          "it is mirrored with the arrow and its shapes");
    check(isLevelOrUpright(points(act(start, RotateSelection{0.5})))
              && fixed(act(start, RotateSelection{0.5})).isNull(),
          "but an arrow that turns is led anew, as the part would be slanted");
}

// The way of an elbow arrow, if its fixed parts are stored as those before these points.
QList<QPointF> wayFixedAt(const SceneState &state, const QList<int> &indices) {
    const QJsonObject arrow = find(state, "Elbo").json;
    QJsonArray fixed;
    for (const int index : indices)
        fixed.append(
            QJsonObject{{"index", index}, {"start", arrow["points"][index - 1]}, {"end", arrow["points"][index]}});
    const bool isStored =
        fixed.isEmpty()
            ? arrow["fixedSegments"].isNull() && arrow["startIsSpecial"].isNull() && arrow["endIsSpecial"].isNull()
            : arrow["fixedSegments"] == fixed && arrow["startIsSpecial"] == false && arrow["endIsSpecial"] == false;
    return isStored ? points(state) : QList<QPointF>();
}

// Excalidraw 0.18.1 stores the same after these drags.
void parting() {
    const SceneState start = drawing({"Elbo"});
    const SceneState middle = act(start, MovePart{2, {450, 999}});
    check(isNear(wayFixedAt(middle, {2}), {{305, 150}, {450, 150}, {450, 350}, {495, 350}}),
          "an upright part goes sideways only, and stays fixed there");
    check(binding(middle, "startBinding") == binding(start, "startBinding")
              && binding(middle, "endBinding") == binding(start, "endBinding")
              && wayFixedAt(act(middle, Undo{}), {}) == points(start),
          "the arrow stays bound, and one step brings its way back");
    const SceneState first = act(start, MovePart{1, {999, 60}});
    check(isNear(wayFixedAt(first, {3}), {{305, 150}, {345, 150}, {345, 60}, {400, 60}, {400, 350}, {495, 350}}),
          "a part at a shape leaves two others behind, straight out of the shape");
    check(isNear(wayFixedAt(act(first, MovePart{4, {430, 0}}), {3, 4}),
                 {{305, 150}, {345, 150}, {345, 60}, {430, 60}, {430, 350}, {495, 350}}),
          "two parts can be fixed next to each other");
    check(isNear(wayFixedAt(act(first, MovePart{5, {0, 450}}), {3, 5}),
                 {{305, 150}, {345, 150}, {345, 60}, {400, 60}, {400, 450}, {455, 450}, {455, 350}, {495, 350}}),
          "so can one at each end");
    check(isNear(wayFixedAt(act(act(start, MovePart{2, {200, 0}}), MovePart{1, {0, 60}}), {3, 4}),
                 {{305, 150}, {345, 150}, {345, 60}, {200, 60}, {200, 350}, {495, 350}}),
          "one that ran back through its shape leaves on the outside");
    check(isNear(wayFixedAt(act(act(first, MovePart{5, {0, 450}}), MovePart{4, {455, 0}}), {3}),
                 {{305, 150}, {345, 150}, {345, 60}, {455, 60}, {455, 350}, {495, 350}}),
          "a part in line with a free one becomes one with it, and others stay fixed");
    for (const SceneState &back : {act(first, MovePart{3, {0, 150.3}}), act(start, MovePart{1, {0, 350.1}})})
        check(isNear(wayFixedAt(back, {}), points(start)), "one that is dragged in line with another is free again");
    SceneState below = first;
    below.selection = {"Ring"};
    check(isNear(wayFixedAt(act(below, MoveSelection{0, 100}), {3}),
                 {{305, 150}, {345, 150}, {345, 60}, {400, 60}, {400, 450}, {495, 450}}),
          "the free parts still follow a shape that moves");
    check(isNear(points(act(act(start, SetGrid{true}), MovePart{2, {453, 0}})),
                 {{305, 150}, {460, 150}, {460, 350}, {495, 350}}),
          "a part snaps to the grid");
    for (const int index : {0, 4})
        check(act(start, MovePart{index, {0, 0}}) == start,
              "there is no part before the first point or after the last");
    check(act(act(start, SetStyle{{{"arrowType", "sharp"}}}), MovePart{1, {0, 0}}).undo.size() == 1,
          "only elbow arrows have such parts");
}

// Excalidraw 0.18.1 stores the same after these double clicks.
void freeing() {
    const SceneState start = drawing({"Elbo"}), middle = act(start, MovePart{2, {450, 0}});
    const SceneState freed = act(middle, FreePart{2});
    check(isNear(wayFixedAt(freed, {}), points(start)), "the only fixed part gives the arrow its own way back");
    check(freed.undo.size() == 2 && wayFixedAt(act(freed, Undo{}), {2}) == points(middle)
              && wayFixedAt(act(act(freed, Undo{}), Redo{}), {}) == points(freed),
          "that is one step to undo and to do again");
    for (const int index : {0, 1, 3, 4})
        check(act(middle, FreePart{index}) == middle, "a part that is not fixed stays as it is");
    const SceneState first = act(start, MovePart{1, {999, 60}}), both = act(first, MovePart{5, {0, 450}});
    check(isNear(wayFixedAt(act(both, FreePart{3}), {3}),
                 {{305, 150}, {400, 150}, {400, 450}, {455, 450}, {455, 350}, {495, 350}}),
          "the way from its shape to the next fixed part is led anew");
    check(isNear(wayFixedAt(act(both, FreePart{5}), {3}),
                 {{305, 150}, {345, 150}, {345, 60}, {400, 60}, {400, 350}, {495, 350}}),
          "so is the way from a fixed part to the other shape");
    const SceneState next = act(first, MovePart{4, {430, 0}});
    check(isNear(wayFixedAt(act(next, FreePart{3}), {4}),
                 {{305, 150}, {364, 150}, {364, 60}, {430, 60}, {430, 350}, {495, 350}}),
          "a part keeps its place while the one before it is free");
    check(isNear(wayFixedAt(act(next, FreePart{4}), {3}), points(next)), "or the one after it");
    const SceneState step = act(act(start, MovePart{2, {450, 0}}), MovePart{3, {0, 250}});
    check(isNear(wayFixedAt(act(step, FreePart{3}), {2}), {{305, 150}, {450, 150}, {450, 350}, {495, 350}}),
          "a part stays fixed when the new way goes on in its line");
    check(isNear(wayFixedAt(act(act(next, FreePart{4}), FreePart{3}), {}), points(start)),
          "without the last one the arrow has its own way again");
}

void partingSpecial() {
    const SceneState below = act(act(drawing({"Elbo"}), MovePart{2, {450, 0}}), MovePoint{0, {200, 206}});
    check(find(below, "Elbo").json["startIsSpecial"] == true
              && isNear(wayFixedAt(act(below, MovePart{3, {470, 0}}), {3}),
                        {{200, 205}, {200, 245}, {470, 245}, {470, 350}, {495, 350}}),
          "a part that was added to leave a shape straight is one like the others then");
}

void partingLoose() {
    const auto between = [](const QList<QPointF> &way, qreal ring) {
        SceneState state = drawing({"Elbo"});
        QJsonObject &json = state.scene.elements[1].json;
        QJsonArray points;
        for (const QPointF point : way)
            points.append(QJsonArray{point.x() - way.first().x(), point.y() - way.first().y()});
        json["x"] = way.first().x();
        json["y"] = way.first().y();
        json["points"] = points;
        if (ring == 0) json["startBinding"] = json["endBinding"] = QJsonValue::Null;
        state.scene.elements[2].json["x"] = ring;
        state.scene.elements[2].json["y"] = 100;
        return state;
    };
    const SceneState loose = between({{0, 0}, {50, 0}, {50, 50}, {100, 50}}, 0);
    check(
        isNear(wayFixedAt(act(loose, MovePart{1, {0, -30}}), {2}), {{0, 0}, {0, -30}, {50, -30}, {50, 50}, {100, 50}}),
        "a part at a loose end leaves one other behind");
    check(isNear(wayFixedAt(act(loose, MovePart{3, {0, 90}}), {3}), {{0, 0}, {50, 0}, {50, 90}, {100, 90}, {100, 50}}),
          "at either end");
    for (const int index : {1, 3})
        check(isNear(wayFixedAt(act(loose, MovePart{index, {0, index == 1 ? 0. : 50.}}), {}), points(loose)),
              "one that stays in its line is not fixed");
    SceneState hooked =
        between({{0, 0}, {30, 0}, {30, 60}, {100, 60}, {100, 120}, {180, 120}, {180, 200}, {100, 200}}, 0);
    hooked.scene.elements[1].json["fixedSegments"] =
        QJsonArray{QJsonObject{{"index", 2}}, QJsonObject{{"index", 4}}, QJsonObject{{"index", 6}}};
    check(isNear(wayFixedAt(act(hooked, FreePart{6}), {2}), {{0, 0}, {30, 0}, {30, 60}, {100, 60}, {100, 200}}),
          "a part that becomes the last one is free too");
    SceneState turned = between({{0, 0}, {300, 0}, {300, -100}, {150, -100}, {150, 100}, {-50, 100}}, 0);
    turned.scene.elements[1].json["fixedSegments"] =
        QJsonArray{QJsonObject{{"index", 2}}, QJsonObject{{"index", 3}}, QJsonObject{{"index", 4}}};
    check(isNear(wayFixedAt(act(turned, FreePart{2}), {2}), {{0, 0}, {150, 0}, {150, 100}, {-50, 100}}),
          "the way does not run into a fixed part and back");
    const SceneState straight = between({{305, 150.01}, {495, 150.01}}, 500);
    check(isNear(wayFixedAt(act(straight, MovePart{1, {0, 60}}), {3}),
                 {{305, 150}, {345, 150}, {345, 60}, {455, 60}, {455, 150}, {495, 150}}),
          "the only part of an arrow goes around on both sides");
    const SceneState close = between({{305, 150.01}, {345, 150.01}}, 350);
    check(isNear(wayFixedAt(act(close, MovePart{1, {0, 60}}), {}), {{305, 150}, {345, 150}}),
          "but not between shapes that are too close");
}

void adding() {
    Style style;
    style.arrowType = "elbow";
    style.endArrowhead = "none";
    const SceneState state = act(drawing({}), AddShape{Shape::Arrow, {290, 150}, {200, 590}, style});
    const Element arrow = state.scene.elements.last();
    check(isNear(arrow.points(), {{305, 150}, {340, 150}, {340, 400}, {200, 400}, {200, 595}}),
          "a new elbow arrow goes around the shapes that it is drawn between");
    check(arrow.json["elbowed"] == true && arrow.json["roundness"].isNull()
              && arrow.json.value("fixedSegments") == QJsonValue::Null
              && arrow.json["startBinding"].toObject().keys() == QStringList{"elementId", "fixedPoint", "focus", "gap"}
              && arrow.json["endBinding"]["elementId"] == "Dmnd" && state.undo.size() == 1,
          "it is stored as Excalidraw stores it");
}

void switching() {
    const auto choose = [](const SceneState &state, const char *type) {
        return act(state, SetStyle{{{"arrowType", type}}});
    };
    const SceneState start = drawing({"Elbo"}), sharp = choose(start, "sharp");
    check(isNear(points(sharp), {{305, 150}, {495, 350}}) && !find(sharp, "Elbo").json.contains("fixedSegments")
              && !binding(sharp, "endBinding").toObject().contains("fixedPoint"),
          "an elbow arrow that is made sharp keeps its ends and nothing of an elbow arrow");
    for (const char *other : {"sharp", "round"}) {
        const SceneState bent = act(choose(start, other), MovePoint{1, {600, 500}, true});
        const SceneState back = choose(bent, "elbow");
        check(points(bent).size() == 3 && isNear(points(back), points(start))
                  && isNear({boundPoint(find(back, "Ring"), binding(back, "endBinding"))}, {{495, 350}})
                  && find(back, "Elbo").json["roundness"].isNull() && back.undo.size() == bent.undo.size() + 1,
              "any other arrow is led between its ends and shapes when it becomes one, in one step");
    }
    SceneState named = start;
    named.scene.elements.append({{{"id", "Name"},
                                  {"type", "text"},
                                  {"containerId", "Elbo"},
                                  {"x", 322.8},
                                  {"y", 140},
                                  {"width", 40},
                                  {"height", 20},
                                  {"fontSize", 16},
                                  {"text", "ref"},
                                  {"originalText", "ref"},
                                  {"labelPosition", 0.1}}});
    check(isNear({find(choose(named, "sharp"), "Name").box().center()}, {{324, 170}}),
          "a label that was dragged a tenth along the arrow stays at its share of it");
    SceneState loose = sharp;
    loose.scene.elements[1].json["endBinding"] = QJsonValue::Null;
    check(binding(choose(loose, "elbow"), "endBinding")["elementId"] == "Ring",
          "an end that lies at a shape binds to it then");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    free();
    bound();
    near();
    others();
    everywhere();
    following();
    dragging();
    fixing();
    parting();
    freeing();
    partingSpecial();
    partingLoose();
    adding();
    switching();
    return failures ? 1 : 0;
}

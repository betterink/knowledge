#include "SceneGeometry.h"
#include "SceneState.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QJsonArray>
#include <QtGui/QPolygonF>
#include <algorithm>
#include <cmath>

using namespace excalidraw;

namespace {

constexpr qint64 now = 1767225600000;

// A bent line, the same on its side, a closed one, and an arrow with a label from a box to a ring.
const char *const lines = R"({"elements": [
    {"id": "Bent", "type": "line", "x": 100, "y": 100, "width": 200, "height": 50, "angle": 0, "version": 4,
     "points": [[0, 0], [100, 50], [200, 0]], "roundness": null, "polygon": false, "startBinding": null},
    {"id": "Side", "type": "line", "x": 100, "y": 300, "width": 200, "height": 50, "angle": 1.5707963267948966,
     "points": [[0, 0], [100, 50], [200, 0]], "roundness": {"type": 2}},
    {"id": "Loop", "type": "line", "x": 100, "y": 500, "width": 100, "height": 100, "polygon": true,
     "points": [[0, 0], [100, 0], [100, 100], [0, 0]]},
    {"id": "Boxx", "type": "rectangle", "x": 400, "y": 100, "width": 100, "height": 100,
     "boundElements": [{"id": "Arrw", "type": "arrow"}]},
    {"id": "Ring", "type": "ellipse", "x": 800, "y": 100, "width": 100, "height": 100},
    {"id": "Arrw", "type": "arrow", "x": 505, "y": 150, "width": 290, "height": 0,
     "points": [[0, 0], [290, 0]], "startBinding": {"elementId": "Boxx", "focus": 0, "gap": 5}, "endBinding": null,
     "boundElements": [{"id": "Word", "type": "text"}]},
    {"id": "Word", "type": "text", "x": 600, "y": 140, "width": 100, "height": 20, "containerId": "Arrw",
     "text": "one two three four five six seven", "originalText": "one two three four five six seven", "fontSize": 10,
     "fontFamily": 5, "lineHeight": 1.25},
    {"id": "Inkk", "type": "freedraw", "x": 0, "y": 0, "width": 9, "height": 9, "points": [[0, 0], [9, 9]]},
    {"id": "Elbo", "type": "arrow", "x": 505, "y": 300, "width": 100, "height": 50, "elbowed": true,
     "points": [[0, 0], [50, 0], [50, 50], [100, 50]]}]})";

SceneState selecting(const ElementIds &ids) { return {parseScene(lines).value(), {}, {}, ids}; }

SceneState act(const SceneState &state, const Edit &edit) { return reduce(state, {edit, now, 7}); }

Element find(const SceneState &state, const QString &id) {
    const QList<Element> &elements = state.scene.elements;
    return *std::find_if(elements.begin(), elements.end(), [&](const Element &each) { return each.id() == id; });
}

// Rounded, where the points show.
QList<QPointF> shown(const SceneState &state, const QString &id) {
    const Element line = find(state, id);
    QList<QPointF> points;
    for (const QPointF at : line.rotation().map(QPolygonF(line.points())))
        points.append(at.toPoint());
    return points;
}

void moving() {
    const SceneState bent = selecting({"Bent"});
    const SceneState start = act(bent, MovePoint{0, {80, 170}});
    const QJsonObject json = find(start, "Bent").json;
    check(json["points"] == QJsonArray{QJsonArray{0, 0}, QJsonArray{120, -20}, QJsonArray{220, -70}},
          "the first point stays the origin of a line, so the others count from it");
    check(json["x"] == 80 && json["y"] == 170 && json["width"] == 220 && json["height"] == 70 && json["version"] == 5,
          "the line takes its place, its size and a new version");
    check(shown(act(bent, MovePoint{1, {200, 300}}), "Bent") == QList<QPointF>{{100, 100}, {200, 300}, {300, 100}}
              && find(act(bent, MovePoint{1, {200, 300}}), "Bent").json["height"] == 200,
          "a point between moves alone");
    check(shown(act(bent, MovePoint{2, {300, 40}}), "Bent") == QList<QPointF>{{100, 100}, {200, 150}, {300, 40}},
          "so does the last");
    const SceneState more = act(bent, MovePoint{1, {150, 90}, true});
    check(shown(more, "Bent") == QList<QPointF>{{100, 100}, {150, 90}, {200, 150}, {300, 100}} && more.undo.size() == 1
              && act(more, Undo{}).scene.elements.first().points().size() == 3,
          "a new point goes between its neighbours, in one step to undo");
    const SceneState beside = act(bent, MovePoint{2, {395, 150}});
    check(!find(beside, "Bent").json.contains("endBinding") && find(beside, "Boxx") == find(bent, "Boxx"),
          "a line binds to nothing");

    const SceneState side = selecting({"Side"});
    QList<QPointF> points = shown(side, "Side");
    points[0] = {260, 180};
    const SceneState turned = act(side, MovePoint{0, points[0]});
    check(shown(turned, "Side") == points && find(turned, "Side").angle() == find(side, "Side").angle(),
          "the points of a turned line show where they were, but for the one that moves");
    check(distanceTo(find(side, "Side"), find(side, "Side").middleBefore(2)) < 0.1,
          "halfway between two points of a curve is on the curve");
}

void closing() {
    const SceneState loop = selecting({"Loop"}), bent = selecting({"Bent"});
    const SceneState closed = act(bent, MovePoint{2, {100, 100}});
    const SceneState moved = act(loop, MovePoint{0, {90, 480}});
    check(shown(moved, "Loop").first() == QPointF(90, 480) && shown(moved, "Loop").last() == QPointF(90, 480)
              && shown(act(loop, MovePoint{3, {90, 480}}), "Loop") == shown(moved, "Loop"),
          "a polygon stays closed by whichever end it is held");
    check(shown(act(loop, MovePoint{1, {90, 480}}), "Loop").first() == QPointF(100, 500), "its corners move alone");
    check(shown(act(bent, MovePoint{2, {106, 108}, false, 10}), "Bent").last() == QPointF(100, 100)
              && shown(act(bent, MovePoint{0, {296, 100}, false, 10}), "Bent").first() == QPointF(300, 100),
          "an end that comes close to the other closes the line");
    check(shown(act(bent, MovePoint{2, {108, 108}, false, 10}), "Bent").last() == QPointF(108, 108)
              && shown(act(bent, MovePoint{2, {108, 108}, false, 10}), "Bent").first() == QPointF(100, 100)
              && shown(act(closed, MovePoint{1, {200, 90}, false, 10}), "Bent")[1] == QPointF(200, 90),
          "further away it does not, nor does a point between");
    check(shown(act(selecting({"Arrw", "Word"}), MovePoint{1, {510, 150}, false, 10}), "Arrw").last()
              == QPointF(510, 150),
          "an arrow of two points never closes");
}

void binding() {
    const SceneState arrow = selecting({"Arrw", "Word"});
    const auto boundTo = [](const SceneState &state, const char *end) {
        return find(state, "Arrw").json.value(end)["elementId"].toString();
    };
    const auto bound = [](const SceneState &state, const QString &shape) {
        return find(state, shape).json["boundElements"].toArray().size();
    };
    const SceneState landed = act(arrow, MovePoint{1, {795, 170}});
    check(boundTo(landed, "endBinding") == "Ring" && bound(landed, "Ring") == 1,
          "an end that is dragged onto a shape binds to it");
    const qreal focus = find(landed, "Arrw").json.value("startBinding")["focus"].toDouble();
    check(boundTo(landed, "startBinding") == "Boxx" && std::abs(focus) > 0.05,
          "the other end stays bound and aims along the new line");
    const SceneState away = act(landed, MovePoint{1, {650, 300}});
    check(boundTo(away, "endBinding").isEmpty() && bound(away, "Ring") == 0 && boundTo(away, "startBinding") == "Boxx",
          "one that is dragged off lets go");
    const SceneState off = act(arrow, MovePoint{0, {600, 300}});
    check(boundTo(off, "startBinding").isEmpty() && bound(off, "Boxx") == 0, "so does the first");
    check(boundTo(act(arrow, MovePoint{1, {760, 150}}), "endBinding").isEmpty()
              && boundTo(act(arrow, MovePoint{1, {760, 150}, false, 40}), "endBinding") == "Ring",
          "a drawing that is small on the screen binds from further away");
    check(boundTo(act(arrow, MovePoint{1, {450, 205}}), "endBinding").isEmpty(),
          "a straight arrow never goes from a shape to itself");
    const SceneState bent = act(landed, MovePoint{1, {650, 300}, true});
    check(boundTo(bent, "startBinding") == "Boxx" && boundTo(bent, "endBinding") == "Ring"
              && find(bent, "Arrw").json["endBinding"] != find(landed, "Arrw").json["endBinding"],
          "a new point between keeps both ends bound");
    SceneState newer = arrow;
    const QJsonObject fixed{{"elementId", "Boxx"}, {"fixedPoint", QJsonArray{1, 0.5}}, {"mode", "orbit"}};
    newer.scene.elements[5].json["startBinding"] = fixed;
    check(find(act(newer, MovePoint{1, {650, 300}}), "Arrw").json["startBinding"] == fixed,
          "a binding to a fixed point is left as it is");
}

void choosing() {
    const SceneState bent = selecting({"Bent"}), chosen = act(bent, SelectPoint{1});
    check(chosen.point == 1 && !(chosen == bent) && chosen.scene == bent.scene && chosen.undo.isEmpty(),
          "choosing a point is no step to undo");
    check(act(chosen, MoveSelection{5, 5}).point == 1 && act(chosen, SetStyle{{{"strokeWidth", 4}}}).point == 1,
          "it stays chosen while its line moves or looks different");
    check(!act(chosen, Select{{150, 125}, 5}).point && !act(chosen, ClearSelection{}).point
              && !act(chosen, ToggleSelect{{400, 150}, 5}).point && !act(chosen, DuplicateSelection{}).point,
          "another tap or selection lets go of it");
    check(act(chosen, MovePoint{2, {300, 40}}).point == 2 && act(chosen, MovePoint{1, {150, 90}, true}).point == 1
              && !act(bent, MovePoint{2, {300, 40}}).point,
          "once one is chosen, the point that moves is");
    check(!act(selecting({"Arrw", "Word"}), SelectPoint{1}).point && !act(selecting({"Elbo"}), SelectPoint{1}).point
              && !act(bent, SelectPoint{3}).point,
          "a line of two points, an elbow arrow and a missing point offer none");
}

void removing() {
    const auto without = [](const SceneState &state, qsizetype index) {
        return act(act(state, SelectPoint{index}), RemovePoint{});
    };
    const SceneState bent = selecting({"Bent"}), first = without(bent, 0);
    const QJsonObject json = find(first, "Bent").json;
    check(json["points"] == QJsonArray{QJsonArray{0, 0}, QJsonArray{100, -50}} && json["x"] == 200 && json["y"] == 150
              && json["width"] == 100 && json["height"] == 50 && json["version"] == 5,
          "without its first point a line starts at the next");
    check(shown(without(bent, 1), "Bent") == QList<QPointF>{{100, 100}, {300, 100}}
              && shown(without(bent, 2), "Bent") == QList<QPointF>{{100, 100}, {200, 150}},
          "any other point goes alone");
    check(first.undo.size() == 1 && shown(act(first, Undo{}), "Bent") == shown(bent, "Bent")
              && shown(act(act(first, Undo{}), Redo{}), "Bent") == shown(first, "Bent"),
          "that is one step to undo and to do again");
    check(!first.point && without(first, 0) == first && act(bent, RemovePoint{}) == bent,
          "a line keeps two points, and all of them while none is chosen");
    const SceneState longer = act(bent, MovePoint{1, {150, 90}, true});
    check(without(longer, 2).point == 1 && without(longer, 0).point == 0, "the point before is chosen next");
    const SceneState side = selecting({"Side"}), straight = without(side, 1);
    check(shown(straight, "Side") == QList<QPointF>{shown(side, "Side").first(), shown(side, "Side").last()},
          "the other points of a turned line show where they were");

    const SceneState square = act(selecting({"Loop"}), MovePoint{3, {90, 610}, true});
    const auto isPolygon = [](const SceneState &state) { return find(state, "Loop").json["polygon"].toBool(); };
    check(shown(without(square, 4), "Loop") == QList<QPointF>{{90, 610}, {200, 500}, {200, 600}, {90, 610}}
              && shown(without(square, 0), "Loop") == QList<QPointF>{{200, 500}, {200, 600}, {90, 610}, {200, 500}}
              && isPolygon(without(square, 4)),
          "a polygon closes without the corner where it was closed");
    check(!isPolygon(without(selecting({"Loop"}), 1)), "a triangle without a corner is no polygon");
}

void lettingGo() {
    const auto without = [](const SceneState &state, qsizetype index) {
        return act(act(state, SelectPoint{index}), RemovePoint{});
    };
    const auto end = [](const SceneState &state, const char *key) { return find(state, "Arrw").json.value(key); };
    const auto bound = [](const SceneState &state, const QString &shape) {
        return find(state, shape).json["boundElements"].toArray().size();
    };
    const SceneState landed = act(selecting({"Arrw", "Word"}), MovePoint{1, {795, 170}});
    const SceneState bent = act(landed, MovePoint{1, {650, 300}, true}), loose = without(bent, 2);
    check(end(loose, "endBinding").isNull() && bound(loose, "Ring") == 0 && bound(loose, "Boxx") == 1
              && end(loose, "startBinding")["elementId"] == "Boxx",
          "the shape at a removed end and its arrow let go of each other");
    const SceneState other = without(bent, 0);
    check(end(other, "startBinding").isNull() && bound(other, "Boxx") == 0 && bound(other, "Ring") == 1,
          "so they do at the start");
    check(end(act(loose, Undo{}), "endBinding") == end(bent, "endBinding") && bound(act(loose, Undo{}), "Ring") == 1,
          "undo ties both again");
    const SceneState straight = without(bent, 1);
    check(end(straight, "startBinding") == end(landed, "startBinding")
              && end(straight, "endBinding") == end(landed, "endBinding"),
          "without a point between, both ends stay bound and aim along the new line");
    const SceneState around = act(bent, MovePoint{2, {450, 205}});
    check(end(around, "endBinding")["elementId"] == "Boxx" && bound(without(around, 2), "Boxx") == 1,
          "a shape at both ends keeps the arrow that still has one there");
}

void following() {
    SceneState arrow = selecting({"Arrw", "Word"});
    const SceneState narrow = act(arrow, MovePoint{1, {545, 400}});
    check(find(narrow, "Word").text().contains('\n') && !find(act(narrow, Undo{}), "Word").text().contains('\n')
              && find(narrow, "Word").box().center().toPoint() == QPoint(525, 275),
          "a label breaks anew and stays in the middle of its arrow");
    arrow.scene.elements[6].json["labelPosition"] = 0.25;
    const QPointF before = find(arrow, "Word").box().center();
    const SceneState carried = act(arrow, MovePoint{1, {795, 350}});
    check((find(carried, "Word").box().center() - before).toPoint() == QPoint(0, 50),
          "one dragged along its arrow stays at its share of it");
    SceneState framed = act(selecting({"Bent"}), AddFrame{{50, 50}, {350, 250}});
    check(!find(framed, "Bent").frameId().isEmpty(), "a frame takes the line in");
    for (const int index : {0, 1, 2})
        framed = act(framed, MovePoint{index, QPointF(100 + index * 100, 600 + index)});
    check(find(framed, "Bent").frameId().isEmpty(), "a line whose points all leave a frame leaves it");
}

void restyling() {
    const auto choose = [](const SceneState &state, const char *type) {
        return act(state, SetStyle{{{"arrowType", type}}});
    };
    const auto type = [](const SceneState &state) { return state.selectionStyle().value("arrowType"); };
    const SceneState bent = act(selecting({"Arrw", "Word"}), MovePoint{1, {650, 300}, true});
    const SceneState round = choose(bent, "round"), sharp = choose(round, "sharp");
    check(type(bent) == "sharp" && type(round) == "round" && type(sharp) == "sharp"
              && find(round, "Arrw").json["roundness"] == QJsonObject{{"type", 2}}
              && find(sharp, "Arrw").json["roundness"].isNull(),
          "an arrow is curved or sharp, as Excalidraw stores it");
    check(shown(round, "Arrw") == shown(bent, "Arrw")
              && find(round, "Arrw").json["startBinding"] == find(bent, "Arrw").json["startBinding"],
          "its points and ends stay");

    SceneState elbow = selecting({"Elbo"});
    const QJsonObject fixed{{"elementId", "Boxx"}, {"focus", 0}, {"gap", 0}, {"fixedPoint", QJsonArray{1, 0.5}}};
    elbow.scene.elements.last().json["y"] = 150;
    elbow.scene.elements.last().json["startBinding"] = fixed;
    for (const char *other : {"sharp", "round"}) {
        const SceneState straight = choose(elbow, other);
        const QJsonObject binding = find(straight, "Elbo").json["startBinding"].toObject();
        check(type(elbow) == "elbow" && type(straight) == other && find(straight, "Elbo").json["elbowed"] == false
                  && shown(straight, "Elbo") == QList<QPointF>{{505, 150}, {605, 200}},
              "an elbow arrow that is no longer one runs straight between its ends");
        check(binding.keys() == QStringList{"elementId", "focus", "gap"} && binding["gap"] == 5,
              "and is bound like any other arrow");
    }
    check(choose(elbow, "sharp").undo.size() == 1 && find(choose(elbow, "sharp"), "Bent") == find(elbow, "Bent"),
          "in one step that changes no line");
}

void offered() {
    check(selecting({"Bent"}).line()->id() == "Bent" && selecting({"Arrw", "Word"}).line()->id() == "Arrw",
          "the points of one line can move, also when it has a label");
    for (const ElementIds &ids : {ElementIds{}, {"Bent", "Side"}, {"Bent", "Boxx"}, {"Boxx"}, {"Elbo"}, {"Inkk"}})
        check(!selecting(ids).line() && act(selecting(ids), MovePoint{0, {0, 0}}).undo.isEmpty(),
              "those of several, of other shapes and of elbow arrows cannot");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    moving();
    closing();
    binding();
    choosing();
    removing();
    lettingGo();
    following();
    restyling();
    offered();
    return failures ? 1 : 0;
}

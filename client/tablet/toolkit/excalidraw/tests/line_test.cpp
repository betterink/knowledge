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
    following();
    restyling();
    offered();
    return failures ? 1 : 0;
}

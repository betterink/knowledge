#include "SceneState.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QJsonArray>
#include <QtCore/QtMath>
#include <algorithm>
#include <cmath>

using namespace excalidraw;

namespace {

constexpr qint64 now = 1767225600000;

// A box, a filled ring, a diamond, a box on its side and a locked box, each 200 by 100.
SceneState shapes() {
    const Scene scene = parseScene(R"({"elements": [
        {"id": "Boxx", "type": "rectangle", "x": 100, "y": 100, "width": 200, "height": 100, "version": 1,
         "fillStyle": "solid", "backgroundColor": "transparent", "boundElements": null},
        {"id": "Ring", "type": "ellipse", "x": 500, "y": 100, "width": 200, "height": 100, "version": 1,
         "fillStyle": "solid", "backgroundColor": "#a5d8ff", "boundElements": [{"id": "Word", "type": "text"}]},
        {"id": "Word", "type": "text", "x": 590, "y": 140, "width": 20, "height": 20, "containerId": "Ring"},
        {"id": "Dmnd", "type": "diamond", "x": 100, "y": 400, "width": 200, "height": 100},
        {"id": "Turn", "type": "rectangle", "x": 500, "y": 400, "width": 200, "height": 100, "angle": 1.5707963267948966},
        {"id": "Lock", "type": "rectangle", "x": 900, "y": 100, "width": 200, "height": 100, "locked": true}]})")
                            .value();
    return {scene, {}, {}, {}};
}

SceneState act(const SceneState &state, const Edit &edit, quint32 seed = 7) { return reduce(state, {edit, now, seed}); }

SceneState selecting(SceneState state, const ElementIds &ids) {
    state.selection = ids;
    return state;
}

Element find(const SceneState &state, const QString &id) {
    const QList<Element> &elements = state.scene.elements;
    return *std::find_if(elements.begin(), elements.end(), [&](const Element &each) { return each.id() == id; });
}

SceneState draw(QPointF from, QPointF to, qreal reach = 0) {
    return act(shapes(), AddShape{Shape::Arrow, from, to, {}, reach});
}

// Of the arrow drawn last: the shape at its end, the focus and the gap, rounded.
QString boundTo(const SceneState &state, const char *end) {
    const QJsonObject binding = state.scene.elements.last().json.value(end).toObject();
    if (binding.isEmpty()) return {};
    const auto rounded = [&](const char *key) {
        return QString::number(std::round(binding[key].toDouble() * 100) / 100 + 0.);
    };
    return binding["elementId"].toString() + ' ' + rounded("focus") + ' ' + rounded("gap");
}

void binding() {
    const SceneState state = draw({0, 120}, {95, 120});
    const Element arrow = state.scene.elements.last();
    check(arrow.json["startBinding"].isNull()
              && arrow.json["endBinding"].toObject().keys() == QStringList{"elementId", "focus", "gap"}
              && boundTo(state, "endBinding") == "Boxx 0.6 5",
          "an arrow's end binds to the shape it reaches, with Excalidraw's focus and gap");
    check(arrow.points() == QList<QPointF>{{0, 120}, {95, 120}}, "it stays where the writer put it");
    check(find(state, "Boxx").json["boundElements"].toArray()
                  == QJsonArray{QJsonObject{{"id", arrow.id()}, {"type", "arrow"}}}
              && find(state, "Boxx").json["version"] == 2 && find(state, "Ring") == find(shapes(), "Ring"),
          "the shape knows its arrow, and no other changes");
    check(state.undo.size() == 1 && act(state, Undo{}).scene.visible().size() == 6
              && find(act(state, Undo{}), "Boxx").json["boundElements"].isNull(),
          "that is one step to undo");
    check(parseScene(toJson(state.scene)) == state.scene, "a binding survives a save");

    const SceneState both = draw({305, 150}, {600, 150});
    check(boundTo(both, "startBinding") == "Boxx 0 5" && boundTo(both, "endBinding") == "Ring 0 14"
              && find(both, "Ring").json["boundElements"].toArray().size() == 2,
          "both ends bind, one of them deep in a filled shape");
    check(boundTo(draw({0, 180}, {95, 180}), "endBinding") == "Boxx -0.6 5"
              && boundTo(draw({0, 350}, {150, 410}), "endBinding") == "Dmnd 0.4 13.42"
              && boundTo(draw({400, 400}, {545, 400}), "endBinding") == "Turn 0.5 5",
          "the focus tells the sides of a shape apart, also of diamonds and turned shapes");
}

void missing() {
    const auto end = [](QPointF from, QPointF to, qreal reach = 0) {
        return boundTo(draw(from, to, reach), "endBinding");
    };
    check(end({0, 150}, {70, 150}).isEmpty() && end({0, 150}, {70, 150}, 30).startsWith("Boxx"),
          "an end beside every shape binds to none, unless the drawing is small on the screen");
    check(end({0, 150}, {200, 150}).isEmpty(), "nor does one in the middle of an empty shape");
    check(end({800, 150}, {895, 150}).isEmpty(), "nor one on a locked shape");
    const SceneState inside = draw({100, 120}, {100, 180});
    check(boundTo(inside, "startBinding").startsWith("Boxx") && boundTo(inside, "endBinding").isEmpty(),
          "an arrow never goes from a shape to itself");
    const SceneState line = act(shapes(), AddShape{Shape::Line, {0, 150}, {95, 150}});
    check(line.scene.elements.last().json["endBinding"].isNull() && find(line, "Boxx") == find(shapes(), "Boxx"),
          "a line binds to nothing");
    SceneState covered = shapes();
    covered.scene.elements[3].json["x"] = 85;
    covered.scene.elements[3].json["y"] = 100;
    check(boundTo(act(covered, AddShape{Shape::Arrow, {0, 150}, {90, 150}}), "endBinding").startsWith("Dmnd"),
          "of two shapes the topmost takes it");
}

void following() {
    const SceneState drawn = draw({305, 150}, {495, 150});
    const QString id = drawn.scene.elements.last().id();
    const auto points = [&](const SceneState &state) { return find(state, id).points(); };
    const SceneState moved = act(selecting(drawn, {"Ring", "Word"}), MoveSelection{40, 60});
    check(points(moved) == QList<QPointF>{{305, 150}, {535, 210}} && boundTo(moved, "endBinding") == "Ring 0 5",
          "a new arrow's end goes along with its shape");
    const SceneState near = act(selecting(drawn, {id}), MoveSelection{0, 10});
    check(boundTo(near, "startBinding") == "Boxx 0.2 5" && find(near, "Boxx") == find(drawn, "Boxx"),
          "an arrow moved along its shape stays bound where it now ends");
    const SceneState away = act(selecting(drawn, {id}), MoveSelection{24, 0});
    check(boundTo(away, "startBinding").isEmpty() && boundTo(away, "endBinding").startsWith("Ring")
              && find(away, "Boxx").json["boundElements"].toArray().isEmpty()
              && find(away, "Ring").json["boundElements"].toArray().size() == 2,
          "one moved off a shape lets go of that shape alone");
    check(boundTo(act(selecting(drawn, {id}), MoveSelection{24, 0, 28}), "startBinding").startsWith("Boxx"),
          "but not within the reach of the pen");
    const SceneState shorter = act(selecting(drawn, {id}), ResizeSelection{Qt::TopLeftCorner, 0.5, 1});
    check(boundTo(shorter, "startBinding").startsWith("Boxx") && boundTo(shorter, "endBinding").isEmpty(),
          "a resized arrow lets go where its end leaves a shape");
    const SceneState together = act(selecting(drawn, {"Boxx", id}), MoveSelection{0, 300});
    check(find(together, id).json["startBinding"] == find(drawn, id).json["startBinding"]
              && boundTo(together, "endBinding").isEmpty(),
          "one moved with a shape stays bound to that shape only");
    const SceneState flipped = act(selecting(near, {"Boxx", "Ring", "Word", id}), FlipSelection{Qt::Vertical});
    check(boundTo(flipped, "startBinding") == "Boxx -0.2 5", "a flipped arrow aims at the other half of its shape");
}

void deleting() {
    const SceneState drawn = draw({305, 150}, {495, 150});
    const QString id = drawn.scene.elements.last().id();
    const auto bound = [](const SceneState &state, const QString &shape) {
        return find(state, shape).json["boundElements"].toArray();
    };
    const SceneState gone = act(selecting(drawn, {"Boxx"}), DeleteSelection{});
    check(find(gone, id).json["startBinding"].isNull()
              && find(gone, id).json["endBinding"] == find(drawn, id).json["endBinding"]
              && find(gone, id).points() == find(drawn, id).points() && find(gone, id).json["version"] == 2,
          "an arrow lets go of a deleted shape alone, and stays where it is");
    const SceneState erased = act(drawn, Erase{{{600, 150}}, 2});
    check(find(erased, id).json["endBinding"].isNull()
              && find(erased, id).json["startBinding"] == find(drawn, id).json["startBinding"],
          "so it does of an erased one");
    const SceneState loose = act(selecting(drawn, {id}), DeleteSelection{});
    check(bound(loose, "Boxx").isEmpty() && bound(loose, "Ring") == bound(shapes(), "Ring"),
          "shapes forget a deleted arrow, but not their labels");
    const SceneState back = act(gone, Undo{}), again = act(act(loose, Undo{}), Redo{});
    check(find(back, id).json["startBinding"] == find(drawn, id).json["startBinding"]
              && bound(back, "Boxx") == bound(drawn, "Boxx")
              && bound(act(loose, Undo{}), "Boxx") == bound(drawn, "Boxx") && bound(again, "Boxx").isEmpty(),
          "undo ties both again, and redo parts them");
    check(find(gone, "Dmnd") == find(drawn, "Dmnd") && find(gone, "Ring") == find(drawn, "Ring"),
          "what was not tied to it does not change");

    const SceneState written = act(shapes(), AddText{{300, 700}, "Free"});
    const QString text = written.scene.elements.last().id();
    const SceneState named = act(written, AddShape{Shape::Arrow, {0, 710}, {295, 710}}, 8);
    check(boundTo(named, "endBinding").startsWith(text)
              && boundTo(act(named, SetText{text, ""}), "endBinding").isEmpty(),
          "nor does an arrow hold on to a text without words");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    binding();
    missing();
    following();
    deleting();
    return failures ? 1 : 0;
}

#include "SceneState.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <algorithm>
#include <cmath>

using namespace excalidraw;

namespace {

constexpr qint64 now = 1767225600000;

SceneState act(const SceneState &state, const Edit &edit, quint32 seed = 7) {
    const SceneState next = reduce(state, {edit, now, seed});
    check(next == reduce(state, {edit, now, seed}), "the same action gives the same scene");
    return next;
}

SceneState fixture() {
    QFile file(FIXTURE);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    return {parseScene(QString::fromUtf8(file.readAll())).value(), {}, {}};
}

Element find(const SceneState &state, const QString &id) {
    const QList<Element> &elements = state.scene.elements;
    return *std::find_if(elements.begin(), elements.end(), [&](const Element &each) { return each.id() == id; });
}

SceneState with(SceneState state, const QString &id, const char *key, const QJsonValue &value) {
    for (Element &element : state.scene.elements)
        if (element.id() == id) element.json[key] = value;
    return state;
}

QStringList deleted(const SceneState &before, const SceneState &after) {
    QStringList ids;
    for (const Element &element : after.scene.elements)
        if (element.isDeleted() && !find(before, element.id()).isDeleted()) ids << element.id();
    return ids;
}

// The visible elements without the keys that every edit renews.
QList<QJsonObject> drawing(const SceneState &state) {
    QList<QJsonObject> drawing;
    for (Element element : state.scene.visible()) {
        for (const char *key : {"version", "versionNonce", "updated"})
            element.json.remove(key);
        drawing << element.json;
    }
    return drawing;
}

int version(const SceneState &state, const QString &id) { return find(state, id).json["version"].toInt(); }

// What Excalidraw expects of any element, but for its random numbers.
QJsonObject expected(const char *type, QRectF box, QJsonObject more) {
    const QJsonValue null = QJsonValue::Null;
    QJsonObject json{{"type", type},
                     {"x", box.x()},
                     {"y", box.y()},
                     {"width", box.width()},
                     {"height", box.height()},
                     {"angle", 0},
                     {"strokeColor", "#e03131"},
                     {"backgroundColor", "transparent"},
                     {"fillStyle", "solid"},
                     {"strokeWidth", 2},
                     {"strokeStyle", "solid"},
                     {"roughness", 0},
                     {"opacity", 100},
                     {"groupIds", QJsonArray()},
                     {"frameId", null},
                     {"index", null},
                     {"roundness", null},
                     {"version", 1},
                     {"isDeleted", false},
                     {"boundElements", null},
                     {"updated", now},
                     {"created", now},
                     {"link", null},
                     {"locked", false}};
    for (auto each = more.begin(); each != more.end(); ++each)
        json[each.key()] = each.value();
    return json;
}

void adds(const Edit &edit, const QJsonObject &expected, const QString &what) {
    const SceneState state = act(fixture(), edit);
    QJsonObject json = state.scene.elements.last().json;
    const QString id = json.take("id").toString();
    check(id.size() == 8 && std::all_of(id.begin(), id.end(), [](QChar c) { return c.isLetterOrNumber(); }),
          what + " has an id Obsidian keeps");
    check(json.take("seed").toInt() > 0 && json.take("versionNonce").toInt() > 0, what + " has its random numbers");
    check(state.scene.elements.size() == 12 && json == expected, what + " has every key of an Excalidraw element");
    check(act(fixture(), edit, 8).scene.elements.last().id() != id, what + " gets another id by another chance");
}

void adding() {
    Style red;
    red.strokeColor = "#e03131";
    const QJsonObject ink{{"simulatePressure", false},
                          {"strokeOptions", QJsonObject{{"variability", "variable"}, {"streamline", 0.2}}}};
    const auto inked = [&](const QJsonArray &points, const QJsonArray &pressures) {
        QJsonObject json = ink;
        json["points"] = points;
        json["pressures"] = pressures;
        return json;
    };
    adds(AddFreedraw{{{10, 20}, {5, 40}, {30, 25}}, {0.25, 0.5, 1}, red},
         expected("freedraw", {10, 20, 25, 20},
                  inked({QJsonArray{0, 0}, QJsonArray{-5, 20}, QJsonArray{20, 5}}, {0.25, 0.5, 1})),
         "ink");
    const QJsonObject box{{"roundness", QJsonObject{{"type", 3}}}}, bent{{"roundness", QJsonObject{{"type", 2}}}};
    adds(AddShape{Shape::Rectangle, {60, 50}, {10, 20}, red}, expected("rectangle", {10, 20, 50, 30}, box),
         "a rectangle drawn backwards");
    adds(AddShape{Shape::Ellipse, {10, 20}, {60, 50}, red}, expected("ellipse", {10, 20, 50, 30}, {}), "an ellipse");
    adds(AddShape{Shape::Diamond, {10, 20}, {60, 50}, red}, expected("diamond", {10, 20, 50, 30}, bent), "a diamond");
    const QJsonValue null = QJsonValue::Null;
    QJsonObject line = bent;
    line["points"] = QJsonArray{QJsonArray{0, 0}, QJsonArray{-50, 30}};
    for (const char *key : {"startBinding", "endBinding", "startArrowhead", "endArrowhead"})
        line[key] = null;
    QJsonObject arrow = line;
    line["polygon"] = false;
    arrow["elbowed"] = false;
    arrow["endArrowhead"] = "arrow";
    adds(AddShape{Shape::Line, {60, 20}, {10, 50}, red}, expected("line", {60, 20, 50, 30}, line), "a line");
    adds(AddShape{Shape::Arrow, {60, 20}, {10, 50}, red}, expected("arrow", {60, 20, 50, 30}, arrow), "an arrow");

    const Element dot = act(fixture(), AddFreedraw{{{10, 20}}, {0.5}}).scene.elements.last();
    check(dot.points().size() == 2 && dot.pressures() == QList<qreal>{0.5, 0.5},
          "a dot has the two points without which Excalidraw drops it");
    check(act(fixture(), AddFreedraw{{{10, 20}, {30, 40}}, {}}).scene.elements.last().json["simulatePressure"].toBool(),
          "ink without pressure asks Excalidraw to simulate it");
    check(act(fixture(), AddShape{Shape::Rectangle, {5, 5}, {5, 5}}) == fixture()
              && act(fixture(), AddFreedraw{{}, {}}) == fixture(),
          "a shape or ink of nothing is not added");
}

void erasing() {
    const SceneState before = fixture();
    const auto erased = [&](const QList<QPointF> &path, qreal radius = 2) {
        return deleted(before, act(before, Erase{path, radius})).join(' ');
    };
    const SceneState after = act(before, Erase{{{300, 10}, {300, 30}}, 2});
    const Element gone = find(after, "Elps0001");
    check(deleted(before, after) == QStringList{"Elps0001"} && after.scene.elements.size() == 11,
          "an erased element stays in the file as deleted");
    check(version(after, "Elps0001") == 13 && gone.json["updated"].toInteger() == now
              && gone.json["versionNonce"] != find(before, "Elps0001").json["versionNonce"],
          "an erased element has a newer version");
    check(find(after, "Dmnd0001") == find(before, "Dmnd0001"), "an element that is not touched is not dated");
    check(erased({{300, 60}}).isEmpty() && erased({{300, 60}}, 40) == "Elps0001", "a ring is erased by its line only");
    check(erased({{480, 60}}) == "Dmnd0001", "a filled shape is erased anywhere on it");
    check(erased({{210, 30}, {210, 90}}) == "Arrw0001", "a fast eraser hits lines between its points");
    check(erased({{40, 270}}).isEmpty() && erased({{90, 225}}) == "Turn0001", "a turned shape is hit where it shows");
    check(erased({{25, 60}}) == "Rect0001 Labl0001" && erased({{100, 60}}) == "Rect0001 Labl0001",
          "a shape and its label are erased together");
    check(erased({{420, 180}}).isEmpty(), "an element that cannot be painted is not erased");
    check(erased({{800, 800}}).isEmpty() && act(before, Erase{{{800, 800}}, 2}) == before, "a miss changes nothing");
    const SceneState locked = with(before, "Elps0001", "locked", true);
    check(act(locked, Erase{{{300, 20}}, 2}) == locked, "a locked element is not erased");
    SceneState grouped = with(before, "Elps0001", "groupIds", QJsonArray{"inner", "outer"});
    grouped = with(grouped, "Dmnd0001", "groupIds", QJsonArray{"outer"});
    check(deleted(grouped, act(grouped, Erase{{{480, 60}}, 2})) == QStringList{"Elps0001", "Dmnd0001"},
          "a group is erased together");
}

void travelling() {
    const SceneState start = fixture();
    const SceneState drawn = act(start, AddShape{Shape::Ellipse, {10, 20}, {60, 50}});
    const QString added = drawn.scene.elements.last().id();
    const SceneState erased = act(drawn, Erase{{{300, 20}}, 2}, 8);
    const SceneState once = act(erased, Undo{}, 9), twice = act(once, Undo{}, 10);
    check(drawing(once) == drawing(drawn) && drawing(twice) == drawing(start), "undo steps back through the drawings");
    check(version(once, "Elps0001") == 14 && version(once, added) == 1, "undo dates only what it changes");
    check(find(twice, added).isDeleted() && version(twice, added) == 2, "undoing an addition deletes it");
    const SceneState again = act(act(twice, Redo{}, 11), Redo{}, 12);
    check(drawing(again) == drawing(erased) && version(again, "Elps0001") == 15, "redo steps forward again");
    check(again.redo.isEmpty() && act(again, Redo{}) == again && act(start, Undo{}) == start,
          "there is nothing beyond either end");
    check(act(once, AddShape{Shape::Line, {0, 0}, {9, 9}}, 13).redo.isEmpty(), "a new edit forgets what was undone");
    SceneState many = start;
    for (quint32 i = 1; i <= 150; ++i)
        many = reduce(many, {AddShape{Shape::Line, {0, 0}, {qreal(i), 9}}, now, i});
    check(many.undo.size() == 100, "undo goes back a hundred edits");
}

} // namespace

int main() {
    adding();
    erasing();
    travelling();
    return failures ? 1 : 0;
}

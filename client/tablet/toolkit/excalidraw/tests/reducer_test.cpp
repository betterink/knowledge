#include "SceneState.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QLineF>
#include <QtCore/QtMath>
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
    return {parseScene(QString::fromUtf8(file.readAll())).value(), {}, {}, {}};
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
    adds(AddShape{Shape::Arrow, {60, 420}, {10, 450}, red}, expected("arrow", {60, 420, 50, 30}, arrow), "an arrow");

    const Style hatched{"#e03131", "#b2f2bb", 4, "dotted", "cross-hatch"};
    QJsonObject styled = box;
    for (const auto &[key, value] : QList<std::pair<QString, QJsonValue>>{{"backgroundColor", "#b2f2bb"},
                                                                          {"strokeWidth", 4},
                                                                          {"strokeStyle", "dotted"},
                                                                          {"fillStyle", "cross-hatch"}})
        styled[key] = value;
    adds(AddShape{Shape::Rectangle, {10, 20}, {60, 50}, hatched}, expected("rectangle", {10, 20, 50, 30}, styled),
         "a hatched rectangle");

    Style faint = red;
    faint.opacity = 40;
    QJsonObject faded = box;
    faded["opacity"] = 40;
    adds(AddShape{Shape::Rectangle, {10, 20}, {60, 50}, faint}, expected("rectangle", {10, 20, 50, 30}, faded),
         "a faint rectangle");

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
    check(erased({{480, 180}}) == "Imag0001", "an image is erased anywhere on it");
    const SceneState unknown = with(before, "Imag0001", "type", "embeddable");
    check(act(unknown, Erase{{{420, 180}}, 2}) == unknown, "an element that cannot be painted is not erased");
    check(erased({{800, 800}}).isEmpty() && act(before, Erase{{{800, 800}}, 2}) == before, "a miss changes nothing");
    const SceneState locked = with(before, "Elps0001", "locked", true);
    check(act(locked, Erase{{{300, 20}}, 2}) == locked, "a locked element is not erased");
    SceneState grouped = with(before, "Elps0001", "groupIds", QJsonArray{"inner", "outer"});
    grouped = with(grouped, "Dmnd0001", "groupIds", QJsonArray{"outer"});
    check(deleted(grouped, act(grouped, Erase{{{480, 60}}, 2})) == QStringList{"Elps0001", "Dmnd0001"},
          "a group is erased together");
    const QRectF diamond = find(before, "Dmnd0001").box();
    const QPointF beside(diamond.left() - 15, diamond.center().y());
    const QRectF shown(beside.x() - 50, 0, 55, 1000);
    check(erased({beside}, 20) == "Dmnd0001" && act(before, Erase{{beside}, 20, shown}) == before,
          "an element outside the part shown is not erased");
    check(act(before, Erase{{beside}, 20, shown.adjusted(0, 0, 20, 0)}) == act(before, Erase{{beside}, 20}),
          "one that shows in part is");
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

ElementIds selected(const SceneState &state, const Edit &edit) { return act(state, edit).selection; }

void selecting() {
    const SceneState start = fixture();
    const auto at = [&](QPointF point) { return selected(start, Select{point, 2}); };
    const auto inside = [&](QRectF loop) {
        return selected(start, SelectInside{{loop.topLeft(), loop.topRight(), loop.bottomRight(), loop.bottomLeft()}});
    };
    check(at({300, 20}) == ElementIds{"Elps0001"} && at({300, 60}).empty(), "a tap selects the paint under it");
    check(at({100, 60}) == ElementIds{"Labl0001", "Rect0001"}, "a label is selected with its shape");
    const SceneState covered = with(start, "Dmnd0001", "x", 40);
    check(selected(covered, Select{{100, 60}, 2}) == ElementIds{"Dmnd0001"}, "a tap selects the topmost element");
    check(at({480, 180}) == ElementIds{"Imag0001"}, "a tap selects an image");
    check(selected(with(start, "Imag0001", "type", "embeddable"), Select{{420, 180}, 2}).empty(),
          "a tap does not select what is not painted");
    check(inside({410, 10, 140, 100}) == ElementIds{"Dmnd0001"}, "a loop selects what it goes around");
    check(inside({200, 40, 10, 40}) == ElementIds{"Arrw0001"}, "a loop selects what it crosses");
    check(inside({30, 70, 20, 20}).empty(), "a loop within a shape does not select the shape");
    const SceneState chosen = act(start, Select{{300, 20}, 2});
    check(chosen.scene == start.scene && chosen.undo.isEmpty(), "selecting is not an edit");
    check(chosen.selectionBounds() == QRectF(240, 20, 120, 80), "the selection has bounds");
    check(selected(chosen, Select{{800, 800}, 2}).empty() && selected(chosen, ClearSelection{}).empty(),
          "a tap on nothing clears the selection");
}

void toggling() {
    const SceneState start = fixture();
    const SceneState one = act(start, ToggleSelect{{300, 20}, 2});
    check(one.selection == ElementIds{"Elps0001"}, "a toggle selects when nothing is selected");
    const SceneState more = act(one, ToggleSelect{{100, 60}, 2});
    check(more.selection == ElementIds{"Elps0001", "Labl0001", "Rect0001"}, "a toggle adds a shape and its label");
    check(act(more, ToggleSelect{{25, 60}, 2}) == one, "a second toggle takes both out again");
    check(act(more, ToggleSelect{{800, 800}, 2}) == more, "a toggle of nothing changes nothing");
    check(more.scene == start.scene && more.undo.isEmpty(), "toggling is not an edit");
}

QStringList changedKeys(const Element &from, const Element &to) {
    QStringList keys;
    for (const QString &key : to.json.keys())
        if (from.json[key] != to.json[key]) keys << key;
    return keys;
}

void styling() {
    const SceneState start = fixture();
    // The rectangle with its label, the ring and the arrow between them.
    const SceneState chosen = act(start, SelectInside{{{10, 10}, {370, 10}, {370, 110}, {10, 110}}});
    const SceneState hatched = act(chosen, SetStyle{{{"backgroundColor", "#ffec99"}, {"fillStyle", "hachure"}}});
    const auto changed = [&](const SceneState &after, const QString &id) {
        return changedKeys(find(start, id), find(after, id)).join(' ');
    };
    check(changed(hatched, "Rect0001") == "backgroundColor fillStyle updated version versionNonce"
              && changed(hatched, "Rect0001") == changed(hatched, "Elps0001"),
          "a style changes the keys it names and dates the shape");
    check(find(hatched, "Rect0001").json["fillStyle"] == "hachure" && version(hatched, "Rect0001") == 13
              && find(hatched, "Rect0001").json["updated"].toInteger() == now,
          "the shape has the new style and version");
    check(changed(hatched, "Labl0001").isEmpty() && changed(hatched, "Arrw0001").isEmpty(),
          "text and arrows have no fill to change");
    check(changed(hatched, "Dmnd0001").isEmpty(), "what is not selected keeps its style");
    check(hatched.selection == chosen.selection && hatched.undo.size() == 1
              && drawing(act(hatched, Undo{})) == drawing(start),
          "a style is one step to undo");
    const SceneState wide = act(chosen, SetStyle{{{"strokeWidth", 4}, {"strokeStyle", "dotted"}, {"version", 99}}});
    check(changed(wide, "Arrw0001") == "strokeStyle strokeWidth updated version versionNonce"
              && version(wide, "Arrw0001") == 13 && changed(wide, "Labl0001").isEmpty(),
          "an arrow takes a stroke, and nothing but a style is taken");
    check(act(hatched, SetStyle{{{"fillStyle", "hachure"}}}) == hatched
              && act(start, SetStyle{{{"strokeWidth", 4}}}) == start,
          "a style that changes nothing is no edit");
    const SceneState faint = act(chosen, SetStyle{{{"opacity", 40}}});
    for (const char *id : {"Rect0001", "Labl0001", "Elps0001", "Arrw0001"})
        check(changed(faint, id) == "opacity updated version versionNonce" && find(faint, id).json["opacity"] == 40,
              QString("%1 takes an opacity and nothing else").arg(id));
    check(parseScene(toJson(faint.scene)) == faint.scene && drawing(act(faint, Undo{})) == drawing(start)
              && drawing(act(act(faint, Undo{}), Redo{})) == drawing(faint),
          "an opacity survives a save, and undo and redo");
    SceneState plain = chosen;
    for (Element &element : plain.scene.elements)
        element.json.remove("opacity");
    check(plain.selectionStyle()["opacity"] == 100, "elements without an opacity show the full one");
    const SceneState image = act(act(start, Select{{480, 180}, 2}), SetStyle{{{"opacity", 20}, {"strokeWidth", 4}}});
    check(changed(image, "Imag0001") == "opacity updated version versionNonce", "an image takes only an opacity");
    const SceneState inked = act(act(start, Select{{280, 170}, 2}),
                                 SetStyle{{{"strokeStyle", "dotted"}, {"strokeWidth", 2}, {"opacity", 60}}});
    check(changed(inked, "Free0001") == "opacity strokeWidth updated version versionNonce",
          "ink has a width and an opacity but no dashes");
}

void reading() {
    const auto style = [](const QList<QPointF> &taps) {
        SceneState state = fixture();
        for (const QPointF tap : taps)
            state = act(state, ToggleSelect{tap, 2});
        return state.selectionStyle();
    };
    check(style({}).isEmpty(), "nothing selected has no style");
    check(style({{300, 20}})
              == QJsonObject{{"opacity", 100},
                             {"strokeColor", "#e03131"},
                             {"backgroundColor", "transparent"},
                             {"fillStyle", "solid"},
                             {"strokeWidth", 2},
                             {"strokeStyle", "solid"},
                             {"roughness", 1}},
          "a shape shows its own style");
    const QJsonValue mixed = QJsonValue::Null;
    check(style({{300, 20}, {480, 60}, {100, 60}})
              == QJsonObject{{"opacity", 100},
                             {"strokeColor", mixed},
                             {"backgroundColor", mixed},
                             {"fillStyle", "solid"},
                             {"strokeWidth", 2},
                             {"strokeStyle", mixed},
                             {"roughness", 1},
                             {"edges", mixed},
                             {"fontSize", 20},
                             {"fontFamily", 5},
                             {"textAlign", "center"}},
          "a selection shows what its shapes share");
    check(style({{260, 250}})
              == QJsonObject{{"opacity", 100},
                             {"strokeColor", "#1e1e1e"},
                             {"fontSize", 20},
                             {"fontFamily", 3},
                             {"textAlign", "left"}},
          "text shows only its opacity, colour, size, font and alignment");
    // The turned rectangle is half as opaque as the rest.
    check(style({{90, 270}})["opacity"] == 50 && style({{90, 270}, {480, 180}})["opacity"].isNull()
              && style({{480, 180}}) == QJsonObject{{"opacity", 100}, {"edges", "sharp"}},
          "a mixed opacity is none, and an image shows only its corners besides");
}

void moving() {
    const SceneState start = fixture();
    const SceneState shape = act(act(start, Select{{100, 60}, 2}), MoveSelection{10, 5});
    check(find(shape, "Rect0001").box() == QRectF(30, 25, 160, 80) && find(shape, "Labl0001").box().x() == 80,
          "a shape moves with its label");
    check(find(shape, "Arrw0001").points() == QList<QPointF>{{190, 65}, {240, 60}}
              && find(shape, "Arrw0001").json["height"].toDouble() == 5,
          "an arrow stays bound to the shape that moved");
    check(version(shape, "Rect0001") == 13 && version(shape, "Arrw0001") == 13
              && find(shape, "Elps0001") == find(start, "Elps0001"),
          "a move dates only what it changes");
    const SceneState both =
        act(act(start, SelectInside{{{10, 10}, {370, 10}, {370, 110}, {10, 110}}}), MoveSelection{7, 0});
    check(find(both, "Arrw0001").points() == QList<QPointF>{{187, 60}, {247, 60}}, "an arrow moves with both its ends");
    check(both.selection.size() == 4 && act(both, MoveSelection{0, 0}) == both, "a move by nothing changes nothing");
    check(drawing(act(both, Undo{})) == drawing(start), "a move can be undone");
    const SceneState loop = with(start, "Arrw0001", "endBinding", QJsonObject{{"elementId", "Rect0001"}});
    check(find(act(act(loop, Select{{100, 60}, 2}), MoveSelection{10, 5}), "Arrw0001").points()
              == QList<QPointF>{{190, 65}, {250, 65}},
          "an arrow bound at both ends moves whole without being selected");
}

bool isNear(QPointF a, QPointF b) { return QLineF(a, b).length() < 0.01; }

void movingTurnedArrows() {
    const SceneState turned = with(fixture(), "Arrw0001", "angle", M_PI_2);
    const auto shown = [&](QPointF shape) {
        const Element arrow = find(act(act(turned, Select{shape, 2}), MoveSelection{0, 40}), "Arrw0001");
        return arrow.rotation().map(QPolygonF(arrow.points()));
    };
    const QPolygonF start = shown({100, 60}), end = shown({300, 20});
    check(isNear(start[0], {210, 70}) && isNear(start[1], {210, 90}), "a turned arrow's start follows its shape alone");
    check(isNear(end[0], {210, 30}) && isNear(end[1], {210, 130}), "so does its end");
}

void movingArrowLabels() {
    SceneState start = fixture();
    QJsonObject label = find(start, "Labl0001").json;
    for (const auto &[key, value] : {std::pair<const char *, QJsonValue>{"id", "Refs0001"},
                                     {"containerId", "Arrw0001"},
                                     {"labelPosition", 0.25},
                                     {"x", 165},
                                     {"y", 47.5}})
        label[key] = value;
    start.scene.elements.append({label});
    const auto placed = [&](const ElementIds &ids) {
        SceneState chosen = start;
        chosen.selection = ids;
        const SceneState moved = act(chosen, MoveSelection{0, 40});
        check(version(moved, "Refs0001") == 13, "a label that follows its arrow is dated");
        return find({{moved.scene.visible(), {}}, {}, {}, {}}, "Refs0001").box().topLeft();
    };
    check(isNear(placed({"Rect0001", "Labl0001", "Elps0001"}), {165, 87.5}),
          "a label dragged along an arrow follows it when both its shapes move");
    const QPointF followed = placed({"Rect0001", "Labl0001"});
    check(followed.x() == 165 && followed.y() > 76 && followed.y() < 79, "it keeps its share of an arrow that bends");
    check(isNear(placed({"Arrw0001", "Refs0001"}), {165, 87.5}), "a selected one moves once");
}

void resizing() {
    const SceneState start = fixture();
    const auto resized = [&](QPointF tap, const ResizeSelection &resize) {
        return act(act(start, Select{tap, 2}), resize);
    };
    const SceneState ring = resized({300, 20}, {Qt::TopLeftCorner, 2, 0.5});
    check(find(ring, "Elps0001").box() == QRectF(240, 20, 240, 40), "a shape resizes from its corner");
    check(find(ring, "Arrw0001").points().last() == QPointF(240, 40), "an arrow stays bound to the shape that resized");
    check(find(resized({300, 20}, {Qt::BottomRightCorner, 0.5, 0.5}), "Elps0001").box() == QRectF(300, 60, 60, 40),
          "a shape resizes from the opposite corner");
    const SceneState labelled = resized({100, 60}, {Qt::TopLeftCorner, 2, 1});
    check(find(labelled, "Rect0001").box() == QRectF(20, 20, 320, 160) && find(labelled, "Labl0001").fontSize() == 40,
          "a labelled shape resizes evenly with its text");
    const SceneState ink = resized({280, 170}, {Qt::TopLeftCorner, 2, 3});
    check(find(ink, "Free0001").points() == QList<QPointF>{{240, 200}, {320, 170}, {400, 230}, {480, 200}},
          "ink resizes point by point");
    const QRectF turned = resized({90, 270}, {Qt::TopLeftCorner, 1, 2}).selectionBounds();
    check(std::abs(turned.width() - 80) < 0.01 && std::abs(turned.height() - 100) < 0.01
              && std::abs(turned.right() - 110) < 0.01 && std::abs(turned.y() - 220) < 0.01,
          "a turned shape resizes along its own sides, away from its own corner");
    check(find(resized({480, 180}, {Qt::TopLeftCorner, 2, 1}), "Imag0001").box() == QRectF(420, 140, 240, 160),
          "an image keeps its proportions");
    const SceneState chosen = act(start, Select{{300, 20}, 2});
    check(act(chosen, ResizeSelection{Qt::TopLeftCorner, -1, 1}) == chosen, "a shape cannot be turned inside out");
}

void resizingTurned() {
    const auto choose = [](const SceneState &state, const ElementIds &ids) {
        return SceneState{state.scene, {}, {}, ids};
    };
    const auto corner = [](const SceneState &state) {
        return find(state, "Elps0001").rotation().map(find(state, "Elps0001").box().topLeft());
    };
    const SceneState start = fixture();
    const SceneState ring = act(choose(start, {"Elps0001"}), RotateSelection{M_PI / 6});
    check(ring.selectionFrame().box == QRectF(240, 20, 120, 80) && ring.selectionFrame().angle == M_PI / 6,
          "the frame of a turned shape is turned as far");
    const SceneState wide = act(ring, ResizeSelection{Qt::TopLeftCorner, 1.5, 0.5});
    const Element shape = find(wide, "Elps0001");
    check(isNear({shape.box().width(), shape.box().height()}, {180, 40}) && shape.angle() == M_PI / 6,
          "each of its sides resizes alone, and it stays turned");
    check(isNear(corner(wide), corner(ring)), "the opposite corner stays where it shows");
    check(isNear(find(wide, "Arrw0001").points().last(),
                 shape.rotation().map(QPointF(shape.box().left(), shape.box().center().y()))),
          "a bound arrow stays at the same spot");
    check(wide.undo.size() == 2 && drawing(act(wide, Undo{})) == drawing(ring), "that is one step to undo");
    const SceneState ink =
        act(choose(with(start, "Free0001", "angle", 1), {"Free0001"}), ResizeSelection{Qt::BottomRightCorner, 2, 1});
    const QList<QPointF> points = find(ink, "Free0001").points();
    check(isNear(points[1] - points[0], {80, -10}) && isNear(points[3] - points[0], {240, 0}),
          "turned ink resizes along its own sides too");

    const SceneState labelled = act(choose(start, {"Rect0001", "Labl0001"}), RotateSelection{M_PI / 6});
    const SceneState larger = act(labelled, ResizeSelection{Qt::TopLeftCorner, 2, 1});
    check(labelled.selectionFrame().box == QRectF(20, 20, 160, 80)
              && std::abs(find(larger, "Rect0001").box().height() - 160) < 0.01
              && std::abs(find(larger, "Labl0001").fontSize() - 40) < 0.01
              && isNear(find(larger, "Labl0001").box().center(), find(larger, "Rect0001").box().center()),
          "a turned shape with a label resizes evenly with its text");
    const SceneState both = choose(ring, {"Elps0001", "Dmnd0001"});
    const QRectF even = find(act(both, ResizeSelection{Qt::TopLeftCorner, 2, 1}), "Elps0001").box();
    check(both.selectionFrame().box == both.selectionBounds() && both.selectionFrame().angle == 0
              && isNear({even.width(), even.height()}, {240, 160}),
          "around several shapes the frame is upright, and a turned one resizes evenly");
}

QPointF centreOf(const SceneState &state, const QString &id) { return find(state, id).box().center(); }

// An arrow's points where they show.
QPolygonF shown(const SceneState &state, const QString &id) {
    const Element element = find(state, id);
    return element.rotation().map(QPolygonF(element.points()));
}

void turning() {
    const SceneState start = fixture();
    const SceneState ring = act(act(start, Select{{300, 20}, 2}), RotateSelection{M_PI / 6});
    check(find(ring, "Elps0001").angle() == M_PI / 6 && isNear(centreOf(ring, "Elps0001"), {300, 60})
              && find(ring, "Elps0001").json["width"] == 120 && version(ring, "Elps0001") == 13,
          "a shape turns about its centre and keeps its size");
    const QPointF end(300 - 60 * std::cos(M_PI / 6), 60 - 60 * std::sin(M_PI / 6));
    check(shown(ring, "Arrw0001")[0] == QPointF(180, 60) && isNear(shown(ring, "Arrw0001")[1], end)
              && find(ring, "Arrw0001").json["endBinding"] == find(start, "Arrw0001").json["endBinding"],
          "an arrow stays on the shape that turned");
    check(ring.undo.size() == 1 && drawing(act(ring, Undo{})) == drawing(start)
              && drawing(act(act(ring, Undo{}), Redo{})) == drawing(ring)
              && parseScene(toJson(ring.scene)) == ring.scene,
          "a turn is one step to undo, and survives a save");
    check(find(act(act(start, Select{{300, 20}, 2}), RotateSelection{-0.5}), "Elps0001").angle() == 2 * M_PI - 0.5,
          "angles run from 0 to a full turn");
    SceneState back = act(ring, RotateSelection{-M_PI / 6});
    for (const qreal angle : {0.1, 0.1, 0.1, -0.3})
        back = act(back, RotateSelection{angle});
    check(find(back, "Elps0001").json["angle"] == 0
              && find(act(ring, RotateSelection{2 * M_PI - M_PI / 6}), "Elps0001").json["angle"] == 0,
          "a shape turned back is exactly upright");

    const SceneState labelled = act(act(start, Select{{100, 60}, 2}), RotateSelection{M_PI_2});
    check(find(labelled, "Labl0001").angle() == M_PI_2 && isNear(centreOf(labelled, "Labl0001"), {100, 60}),
          "a label turns with its shape");
    check(labelled.pivot() && labelled.pivot()->angle == M_PI_2, "which still turns as one shape");
    SceneState line = act(act(start, Select{{100, 200}, 5}), RotateSelection{1});
    line = act(line, RotateSelection{1});
    check(line.selection == ElementIds{"Line0001"} && isNear(centreOf(line, "Line0001"), centreOf(start, "Line0001")),
          "a lopsided shape turns about the same point each time");
    check(act(labelled, RotateSelection{0}) == labelled && act(start, RotateSelection{1}) == start,
          "a turn by nothing or of nothing is no edit");
}

void turningSeveral() {
    const SceneState start = fixture();
    // The rectangle with its label, the ring and the arrow between them, about (190, 60).
    const SceneState chosen = act(start, SelectInside{{{10, 10}, {370, 10}, {370, 110}, {10, 110}}});
    const SceneState all = act(chosen, RotateSelection{M_PI_2});
    check(isNear(centreOf(all, "Rect0001"), {190, -30}) && isNear(centreOf(all, "Labl0001"), {190, -30})
              && isNear(centreOf(all, "Elps0001"), {190, 170}),
          "several shapes turn about the middle of them all");
    check(find(all, "Rect0001").angle() == M_PI_2 && find(all, "Rect0001").box().size() == QSizeF(160, 80),
          "each of them turns as far");
    check(isNear(shown(all, "Arrw0001")[0], {190, 50}) && isNear(shown(all, "Arrw0001")[1], {190, 110})
              && find(all, "Arrw0001").json["startBinding"] == find(start, "Arrw0001").json["startBinding"],
          "the arrow between them turns with them and stays bound");
    const SceneState moved = act(act(all, Select{{190, 230}, 2}), MoveSelection{10, 5});
    check(moved.selection == ElementIds{"Elps0001"} && isNear(shown(moved, "Arrw0001")[0], {190, 50})
              && isNear(shown(moved, "Arrw0001")[1], {200, 115}),
          "a turned arrow follows one of its shapes");

    const SceneState both = act(act(chosen, ToggleSelect{{210, 60}, 2}), RotateSelection{M_PI_2});
    check(!both.selection.count("Arrw0001") && isNear(shown(both, "Arrw0001")[1], {190, 110}),
          "an arrow bound at both ends turns whole without being selected");

    const SceneState arrow = act(act(start, Select{{210, 60}, 2}), RotateSelection{M_PI_2});
    check(isNear(shown(arrow, "Arrw0001")[1], {210, 90}) && find(arrow, "Arrw0001").json["startBinding"].isNull()
              && find(arrow, "Arrw0001").json["endBinding"].isNull(),
          "an arrow that turns alone lets go of its shapes");
    check(find(arrow, "Rect0001").json["boundElements"].toArray()
                  == QJsonArray{QJsonObject{{"id", "Labl0001"}, {"type", "text"}}}
              && find(arrow, "Elps0001").json["boundElements"].toArray().isEmpty() && version(arrow, "Elps0001") == 13,
          "and they of it");
    const SceneState named =
        act(act(act(start, AddText{{210, 60}, "to", {}, "Arrw0001"}), Select{{210, 60}, 2}), RotateSelection{M_PI_2});
    const auto label = std::find_if(named.scene.elements.begin(), named.scene.elements.end(),
                                    [](const Element &each) { return each.containerId() == "Arrw0001"; });
    check(label->json["angle"] == 0 && isNear(label->box().center(), {210, 60}), "its label stays level");

    const SceneState elbow = with(start, "Arrw0001", "elbowed", true);
    check(!act(elbow, Select{{210, 60}, 2}).pivot()
              && drawing(act(act(elbow, Select{{210, 60}, 2}), RotateSelection{1})) == drawing(elbow),
          "an elbow arrow does not turn alone");
    const SceneState bent = act(SceneState{elbow.scene, {}, {}, chosen.selection}, RotateSelection{M_PI_2});
    check(find(bent, "Arrw0001").json["angle"] == 0 && isNear(find(bent, "Arrw0001").points()[1], {190, 110}),
          "among others its points do, as Excalidraw gives it no angle");
    const SceneState framed = act(act(start, AddFrame{{10, 10}, {370, 110}}), Select{{12, 10}, 2});
    check(framed.selection.size() == 1 && !framed.pivot() && act(framed, RotateSelection{1}) == framed,
          "frames never turn");
}

void deleting() {
    const SceneState start = fixture();
    const SceneState gone = act(act(start, Select{{100, 60}, 2}), DeleteSelection{});
    check(deleted(start, gone) == QStringList{"Rect0001", "Labl0001"} && gone.selection.empty(),
          "deleting takes the whole selection");
    check(drawing(act(gone, Undo{})) == drawing(start), "a deletion can be undone");
    const SceneState drawn = act(start, AddShape{Shape::Ellipse, {600, 20}, {660, 50}});
    const SceneState chosen = act(drawn, Select{{630, 20}, 2});
    check(chosen.selection.size() == 1 && act(chosen, Undo{}).selection.empty(), "what undo removes is not selected");
}

// A frame that holds a labelled box and an arrow to a disk beside it, and is under a dot.
SceneState framed() {
    return {parseScene(R"({"elements": [
        {"id": "Boxx0001", "type": "rectangle", "x": 120, "y": 120, "width": 60, "height": 40, "frameId": "Fram0001"},
        {"id": "Labl0001", "type": "text", "x": 130, "y": 130, "width": 40, "height": 20, "containerId": "Boxx0001"},
        {"id": "Arrw0001", "type": "arrow", "x": 180, "y": 140, "points": [[0, 0], [140, 0]], "frameId": "Fram0001",
         "startBinding": {"elementId": "Boxx0001"}, "endBinding": {"elementId": "Disk0001"}},
        {"id": "Disk0001", "type": "ellipse", "x": 320, "y": 120, "width": 40, "height": 40, "frameId": null},
        {"id": "Fram0001", "type": "frame", "x": 100, "y": 100, "width": 200, "height": 100, "strokeColor": "#bbb"},
        {"id": "Dott0001", "type": "ellipse", "x": 250, "y": 170, "width": 10, "height": 10, "frameId": null}]})")
                .value(),
            {},
            {},
            {}};
}

QString frameOf(const SceneState &state, const QString &id) { return find(state, id).frameId(); }

const Select frameEdge{{100, 150}, 2};

void movingFrames() {
    const SceneState start = framed();
    check(selected(start, frameEdge) == ElementIds{"Fram0001"} && selected(start, Select{{220, 180}, 2}).empty(),
          "a frame is selected by its edge only");
    const SceneState moved = act(act(start, frameEdge), MoveSelection{0, 50});
    check(find(moved, "Fram0001").box().top() == 150 && find(moved, "Boxx0001").box().top() == 170
              && find(moved, "Labl0001").box().top() == 180,
          "a frame takes its contents and their labels along");
    check(find(moved, "Arrw0001").box().top() == 190 && find(moved, "Disk0001") == find(start, "Disk0001")
              && find(moved, "Dott0001") == find(start, "Dott0001"),
          "what it does not hold stays");
    check(moved.undo.size() == 1 && drawing(act(moved, Undo{})) == drawing(start), "that is one step to undo");
    check(moved.selection == ElementIds{"Fram0001"} && frameOf(moved, "Boxx0001") == "Fram0001",
          "the contents stay in the frame without being selected");
}

void addingFrames() {
    const QJsonValue null = QJsonValue::Null;
    adds(AddFrame{{60, 50}, {10, 20}}, expected("frame", {10, 20, 50, 30}, {{"strokeColor", "#bbb"}, {"name", null}}),
         "a frame");
    check(act(fixture(), AddFrame{{60, 50}, {10, 20}, 60}).scene.elements.last().json["opacity"] == 60,
          "a frame takes the opacity chosen");
    check(act(fixture(), AddFrame{{10, 20}, {10, 20}}) == fixture(), "a tap adds no frame");
    // Its label is wider than the box.
    const SceneState start = act(act(with(framed(), "Labl0001", "width", 300), frameEdge), DeleteSelection{});
    const SceneState state = act(start, AddFrame{{110, 110}, {330, 190}});
    const QString frame = state.scene.elements.last().id();
    check(frameOf(state, "Boxx0001") == frame && frameOf(state, "Labl0001") == frame
              && frameOf(state, "Dott0001") == frame && version(state, "Boxx0001") == version(start, "Boxx0001") + 1,
          "a frame takes in the shapes wholly inside, with their labels");
    check(frameOf(state, "Arrw0001") == frame && frameOf(state, "Disk0001").isEmpty()
              && version(state, "Disk0001") == version(start, "Disk0001"),
          "and leaves one across its edge alone");
    check(state.undo.size() == start.undo.size() + 1 && drawing(act(state, Undo{})) == drawing(start),
          "that is one step to undo");
    const SceneState second = act(framed(), AddFrame{{90, 90}, {400, 210}});
    check(frameOf(second, "Boxx0001") == "Fram0001" && frameOf(second, "Disk0001") == second.scene.elements.last().id(),
          "shapes in another frame stay there");
    const SceneState beside = act(framed(), AddFrame{{500, 500}, {600, 600}});
    check(frameOf(beside, "Dott0001").isEmpty(), "a frame elsewhere changes nothing");
}

void addingFramesAroundGroups() {
    SceneState grouped = act(act(framed(), frameEdge), DeleteSelection{});
    for (const char *id : {"Boxx0001", "Labl0001", "Disk0001"})
        grouped = with(grouped, id, "groupIds", QJsonArray{"group"});
    const SceneState half = act(grouped, AddFrame{{110, 110}, {330, 190}});
    check(frameOf(half, "Boxx0001").isEmpty() && frameOf(half, "Labl0001").isEmpty()
              && frameOf(half, "Disk0001").isEmpty() && frameOf(half, "Dott0001") == half.scene.elements.last().id(),
          "a frame drawn around half a group leaves it out");
    const SceneState whole = act(grouped, AddFrame{{110, 110}, {370, 190}});
    const QString frame = whole.scene.elements.last().id();
    check(frameOf(whole, "Boxx0001") == frame && frameOf(whole, "Labl0001") == frame
              && frameOf(whole, "Disk0001") == frame,
          "one drawn around all of it takes it in");
}

void namingFrames() {
    const SceneState start = framed();
    const auto name = [](const SceneState &state) -> QJsonValue { return find(state, "Fram0001").json["name"]; };
    const SceneState named = act(start, SetText{"Fram0001", " Read\npath "});
    check(name(named) == "Read path" && version(named, "Fram0001") == 1 && named.undo.size() == 1,
          "a frame's name is kept on one line");
    check(act(named, SetText{"Fram0001", "Read path"}) == named && act(start, SetText{"Fram0001", " "}) == start,
          "the same name is no edit");
    check(act(named, frameEdge).selectionBounds() == QRectF(100, 100, 200, 100), "a frame is held without its name");
    // Its name spans 79.5 to 97 above the corner at (100, 100).
    const Select onName{{115, 85}, 2};
    check(act(start, onName).selection == ElementIds{"Fram0001"}, "a frame is picked by its name");
    check(act(act(start, onName), ToggleSelect{onName.point, 2}).selection.empty(), "and let go by it");
    check(act(start, Select{{280, 85}, 2}).selection.empty(), "but not beside the name");
    const SceneState plain = act(named, SetText{"Fram0001", ""});
    check(name(plain).isNull() && !find(plain, "Fram0001").isDeleted(), "a frame without a name stays");
}

void joiningFrames() {
    const SceneState start = framed();
    const SceneState box = act(start, Select{{120, 125}, 2});
    const SceneState out = act(box, MoveSelection{0, 200});
    check(frameOf(out, "Boxx0001").isEmpty() && find(out, "Boxx0001").json["frameId"].isNull()
              && frameOf(out, "Labl0001").isEmpty(),
          "a shape that leaves the frame is let go, or Excalidraw would hide it");
    check(frameOf(act(box, MoveSelection{-40, 0}), "Boxx0001") == "Fram0001", "a shape across the edge stays");
    const SceneState back = act(out, MoveSelection{0, -200});
    check(frameOf(back, "Boxx0001") == "Fram0001" && frameOf(back, "Labl0001") == "Fram0001",
          "a shape moved inside joins with its label");
    check(frameOf(act(out, MoveSelection{-25, -200}), "Labl0001").isEmpty(), "a label does not join without its shape");
    const SceneState disk = act(start, Select{{320, 140}, 2});
    check(frameOf(act(disk, MoveSelection{-40, 0}), "Disk0001").isEmpty(), "a shape across the edge does not join");
    const auto added = [&](const Edit &edit) { return act(start, edit).scene.elements.last().frameId(); };
    check(added(AddShape{Shape::Line, {210, 180}, {230, 180}}) == "Fram0001"
              && added(AddFreedraw{{{210, 180}, {230, 190}}, {}}) == "Fram0001"
              && added(AddShape{Shape::Line, {210, 180}, {330, 180}}).isEmpty(),
          "what is drawn inside a frame belongs to it");
    check(act(disk, MoveSelection{0, 0}) == disk && frameOf(act(disk, MoveSelection{5, 0}), "Dott0001").isEmpty()
              && frameOf(act(disk, ResizeSelection{Qt::TopLeftCorner, 2, 2}), "Dott0001").isEmpty(),
          "a change of one shape leaves the frames of others alone");
}

void joiningFramesInGroups() {
    SceneState grouped = framed();
    for (const char *id : {"Boxx0001", "Labl0001", "Disk0001"})
        grouped = with(with(grouped, id, "groupIds", QJsonArray{"group"}), id, "frameId", QJsonValue::Null);
    const SceneState chosen = act(grouped, Select{{320, 140}, 2});
    const auto frames = [](const SceneState &state) {
        return QStringList{frameOf(state, "Boxx0001"), frameOf(state, "Labl0001"), frameOf(state, "Disk0001")};
    };
    const SceneState out = act(chosen, MoveSelection{0, 200});
    const SceneState half = act(out, MoveSelection{0, -200});
    check(frames(half) == QStringList{"", "", ""}, "half a group inside a frame does not join it");
    const SceneState wide = act(act(half, frameEdge), ResizeSelection{Qt::TopLeftCorner, 1.5, 1});
    check(frames(wide) == QStringList{"Fram0001", "Fram0001", "Fram0001"}, "a group wholly inside joins as one");
    const SceneState across = act(act(wide, Select{{320, 140}, 2}), MoveSelection{200, 0});
    check(frames(across) == QStringList{"Fram0001", "Fram0001", "Fram0001"}, "it stays while a part is inside");
    check(frames(act(across, MoveSelection{200, 0})) == QStringList{"", "", ""}, "and leaves as one");
}

void resizingFrames() {
    const SceneState start = framed();
    const SceneState chosen = act(start, frameEdge);
    const SceneState wide = act(chosen, ResizeSelection{Qt::TopLeftCorner, 1.5, 1});
    check(find(wide, "Fram0001").box() == QRectF(100, 100, 300, 100)
              && find(wide, "Boxx0001") == find(start, "Boxx0001"),
          "a resized frame leaves its contents as they are");
    check(frameOf(wide, "Disk0001") == "Fram0001" && frameOf(wide, "Dott0001") == "Fram0001",
          "it takes in what now lies inside");
    const SceneState narrow = act(chosen, ResizeSelection{Qt::TopRightCorner, 0.3, 1});
    check(frameOf(narrow, "Boxx0001").isEmpty() && frameOf(narrow, "Labl0001").isEmpty()
              && frameOf(narrow, "Arrw0001") == "Fram0001",
          "it lets go of what now lies outside");
}

void deletingFrames() {
    const SceneState start = framed();
    const SceneState chosen = act(start, frameEdge);
    const SceneState once = act(chosen, DeleteSelection{});
    check(deleted(start, once) == QStringList{"Fram0001"} && frameOf(once, "Boxx0001").isEmpty()
              && once.selection == ElementIds{"Arrw0001", "Boxx0001", "Labl0001"},
          "a frame deleted alone leaves its contents selected");
    check(deleted(once, act(once, DeleteSelection{})).size() == 3, "deleting again takes them too");
    const QStringList all{"Boxx0001", "Labl0001", "Arrw0001", "Disk0001", "Fram0001"};
    const SceneState both = act(chosen, ToggleSelect{{320, 140}, 2});
    check(deleted(start, act(both, DeleteSelection{})) == all, "a frame deleted with a shape takes its contents");
    check(deleted(start, act(start, Erase{{frameEdge.point}, 2})).size() == 4, "so does an erased frame");
}

Element copyOf(const SceneState &state, const QString &id) {
    const QList<Element> &elements = state.scene.elements;
    const Element original = find(state, id);
    return *std::find_if(elements.begin(), elements.end(), [&](const Element &each) {
        return state.selection.count(each.id()) && each.type() == original.type();
    });
}

void duplicating() {
    const SceneState start = fixture();
    const SceneState both = act(act(start, Select{{100, 60}, 2}), DuplicateSelection{});
    const Element rectangle = copyOf(both, "Rect0001"), label = copyOf(both, "Labl0001");
    const QStringList dated{"created", "id", "seed", "updated", "version", "versionNonce", "x", "y"};
    check(changedKeys(find(start, "Rect0001"), rectangle) == QStringList{"boundElements"} + dated
              && changedKeys(find(start, "Labl0001"), label) == QStringList{"containerId"} + dated,
          "a copy is like what it copies in every other key");
    check(rectangle.box() == QRectF(30, 30, 160, 80) && label.box().topLeft() == QPointF(80, 57.5)
              && rectangle.id().size() == 8 && rectangle.json["seed"] != find(start, "Rect0001").json["seed"],
          "it lies a little aside under an id Obsidian keeps");
    check(label.containerId() == rectangle.id()
              && rectangle.json["boundElements"] == QJsonArray{QJsonObject{{"id", label.id()}, {"type", "text"}}},
          "a copied label belongs to the copied shape, which has no arrow");
    check(both.selection == ElementIds{rectangle.id(), label.id()} && both.scene.elements[2] == rectangle
              && both.scene.elements[3] == label,
          "the copies are selected and lie right above");
    check(drawing(act(both, Undo{})) == drawing(start) && both.undo.size() == 1, "that is one step to undo");
    check(act(start, DuplicateSelection{}) == start, "without a selection there is nothing to copy");

    const SceneState alone = act(act(start, Select{{210, 60}, 2}), DuplicateSelection{});
    const Element free = copyOf(alone, "Arrw0001");
    check(free.json["startBinding"].isNull() && free.json["endBinding"].isNull() && free.points().size() == 2,
          "an arrow copied alone is bound to nothing");
    SceneState all = start;
    all.selection = {"Arrw0001", "Elps0001", "Labl0001", "Rect0001"};
    const SceneState twice = act(with(all, "Elps0001", "index", "a3"), DuplicateSelection{});
    const Element arrow = copyOf(twice, "Arrw0001"), ellipse = copyOf(twice, "Elps0001");
    check(arrow.json["startBinding"]["elementId"] == copyOf(twice, "Rect0001").id()
              && arrow.json["endBinding"]["elementId"] == ellipse.id()
              && arrow.json["endBinding"]["fixedPoint"] == QJsonArray{0, 0.5}
              && ellipse.json["boundElements"][0]["id"] == arrow.id(),
          "an arrow copied with its shapes is bound to the copies");
    check(ellipse.json["index"].isNull(), "Excalidraw numbers a copy by its place");
}

void duplicatingTogether() {
    SceneState grouped = fixture();
    for (const char *id : {"Elps0001", "Dmnd0001"})
        grouped = with(grouped, id, "groupIds", QJsonArray{"inner", "outer"});
    grouped = with(grouped, "Imag0001", "groupIds", QJsonArray{"outer"});
    const SceneState copied = act(act(grouped, Select{{300, 20}, 2}), DuplicateSelection{});
    const auto groups = [&](const QString &id) { return copyOf(copied, id).json["groupIds"].toArray(); };
    const QJsonArray inner = groups("Elps0001");
    check(copied.selection.size() == 3 && inner == groups("Dmnd0001") && groups("Imag0001") == QJsonArray{inner[1]},
          "copies of a group are grouped alike");
    check(inner[0] != inner[1] && inner[0] != "inner" && inner[1] != "outer", "but in groups of their own");
    const QList<Element> &elements = copied.scene.elements;
    check(elements[7].id() == "Imag0001" && copied.selection.count(elements[8].id())
              && copied.selection.count(elements[10].id()) && elements[11].id() == "Turn0001",
          "they lie together above the whole group");

    const SceneState start = framed();
    const SceneState frame = act(act(start, frameEdge), DuplicateSelection{});
    const QString id = copyOf(frame, "Fram0001").id();
    // What each element from the original frame up is.
    QStringList held;
    for (const Element &element : frame.scene.elements.mid(4))
        held << element.json["type"].toString() + (element.frameId() == id ? " in the copy" : "");
    check(frame.selection == ElementIds{id}
              && held
                     == QStringList{"frame", "rectangle in the copy", "text in the copy", "arrow in the copy", "frame",
                                    "ellipse"},
          "a frame is copied with what it holds");
    const SceneState box = act(act(start, Select{{120, 125}, 2}), DuplicateSelection{});
    check(copyOf(box, "Boxx0001").frameId() == "Fram0001", "a copy of what it holds stays in it");
}

// From back to front: two shapes, a group, a labelled shape, a frame that holds two, and a shape.
SceneState stacked() {
    return {parseScene(R"({"elements": [
        {"id": "A", "type": "ellipse", "index": "a1", "version": 1}, {"id": "gone", "type": "ellipse", "isDeleted": true},
        {"id": "B", "type": "ellipse", "index": "a2", "version": 1}, {"id": "C", "type": "ellipse", "groupIds": ["g"]},
        {"id": "D", "type": "ellipse", "groupIds": ["g"]}, {"id": "E", "type": "rectangle"},
        {"id": "e", "type": "text", "containerId": "E"}, {"id": "F", "type": "ellipse", "frameId": "H"},
        {"id": "G", "type": "ellipse", "frameId": "H"}, {"id": "H", "type": "frame", "width": 90, "height": 90},
        {"id": "I", "type": "ellipse", "x": 200}]})")
                .value(),
            {},
            {},
            {}};
}

QString order(const SceneState &state) {
    QString ids;
    for (const Element &element : state.scene.visible())
        ids += element.id();
    return ids;
}

void pasting() {
    const SceneState start = fixture();
    const auto selected = [](const SceneState &from, const QString &type) {
        for (const Element &element : from.scene.elements)
            if (from.selection.count(element.id()) && element.json["type"] == type) return element;
        return Element{};
    };
    const QList<Element> box = act(start, Select{{100, 60}, 2}).copied();
    const SceneState once = act(start, Paste{box, {500, 400}});
    const Element rectangle = selected(once, "rectangle"), label = selected(once, "text");
    const QStringList dated{"created", "id", "seed", "updated", "version", "versionNonce", "x", "y"};
    check(box.size() == 2 && rectangle.box() == QRectF(420, 360, 160, 80)
              && label.box().topLeft() == QPointF(470, 387.5),
          "copies lie around the given point as their originals lay");
    check(changedKeys(find(start, "Rect0001"), rectangle) == QStringList{"boundElements"} + dated
              && label.containerId() == rectangle.id() && rectangle.json.value("boundElements")[0]["id"] == label.id()
              && rectangle.json.value("boundElements").toArray().size() == 1,
          "a pasted label belongs to the pasted shape, which has no arrow");
    check(once.selection == ElementIds{rectangle.id(), label.id()} && once.scene.elements.last() == label
              && once.scene.elements.mid(0, start.scene.elements.size()) == start.scene.elements,
          "they are selected on top of all others, which stay");
    check(drawing(act(once, Undo{})) == drawing(start) && once.undo.size() == 1, "that is one step to undo");
    const SceneState gone = act(act(start, Select{{100, 60}, 2}), DeleteSelection{});
    const SceneState twice = act(act(gone, Paste{box, {500, 400}}, 8), Paste{box, {500, 500}}, 9);
    check(twice.scene.visible().size() == start.scene.visible().size() + 2, "a copy outlives its original, any times");
    const auto third = [&](const SceneState &state) {
        return selected(act(act(state, Paste{box, {500, 400}}, 8), Paste{box, {500, 400}}, 9), "rectangle").box();
    };
    check(third(once) == rectangle.box().translated(20, 20), "pasted again in one place, each lies beside the last");
    check(third(act(once, MoveSelection{0, 50})) == rectangle.box().translated(10, 10),
          "but not beside one that was moved away");
    check(start.copied().isEmpty() && act(once, Paste{{}, {0, 0}}) == once, "nothing copied is nothing to paste");

    SceneState tied = start;
    tied.selection = {"Arrw0001", "Rect0001", "Labl0001"};
    const SceneState arrows = act(start, Paste{tied.copied(), {500, 400}});
    check(selected(arrows, "arrow").json.value("startBinding")["elementId"] == selected(arrows, "rectangle").id()
              && selected(arrows, "arrow").json.value("endBinding").isNull(),
          "an arrow is bound to the pasted shape, but not to one that was not copied");
    SceneState grouped = start;
    for (const char *id : {"Elps0001", "Dmnd0001"})
        grouped = with(grouped, id, "groupIds", QJsonArray{"group"});
    const SceneState group = act(grouped, Paste{act(grouped, Select{{300, 20}, 2}).copied(), {500, 400}});
    check(!selected(group, "ellipse").groupId().isEmpty() && selected(group, "ellipse").groupId() != "group"
              && selected(group, "ellipse").groupId() == selected(group, "diamond").groupId(),
          "a pasted group is a group of its own");
}

void pastingFrames() {
    const SceneState start = framed();
    const auto holds = [](const SceneState &state, const QString &frame) {
        QStringList types;
        for (const Element &element : state.scene.elements)
            if (element.frameId() == frame) types << element.json["type"].toString();
        return types.join(' ');
    };
    const SceneState frame = act(start, Paste{act(start, frameEdge).copied(), {900, 900}});
    check(frame.selection.size() == 1 && holds(frame, *frame.selection.begin()) == "rectangle text arrow"
              && holds(frame, "Fram0001") == holds(start, "Fram0001"),
          "a frame is pasted with what it holds and selected alone");
    const QList<Element> box = act(start, Select{{120, 125}, 2}).copied();
    const SceneState outside = act(start, Paste{box, {900, 900}}), inside = act(start, Paste{box, {240, 150}});
    check(outside.selection.size() == 2 && outside.scene.elements.last().frameId().isEmpty()
              && inside.scene.elements.last().frameId() == "Fram0001",
          "what was copied from a frame belongs to the one it lands in, if any");
    const SceneState elsewhere = act(act(fixture(), Select{{480, 60}, 2}), Paste{box, {900, 900}});
    check(elsewhere.selection.size() == 2 && !elsewhere.selection.count("Dmnd0001"),
          "what was selected before the paste is not any more");
    for (const Element &element : elsewhere.scene.elements)
        check(element.frameId().isEmpty(), "a frame that is not there holds nothing");
}

void ordering() {
    const auto put = [](const ElementIds &ids, Order to, int times = 1) {
        SceneState state = stacked();
        state.selection = ids;
        for (int i = 0; i < times; ++i)
            state = act(state, OrderSelection{to});
        return order(state);
    };
    check(order(stacked()) == "ABCDEeFGHI", "the scene starts from back to front");
    check(put({"A"}, Order::Forward) == "BACDEeFGHI" && put({"A"}, Order::Forward, 2) == "BCDAEeFGHI"
              && put({"A"}, Order::Forward, 3) == "BCDEeAFGHI" && put({"A"}, Order::Forward, 4) == "BCDEeFGHAI",
          "a step forward passes a shape, a group, a labelled shape or a frame");
    check(put({"I"}, Order::Backward) == "ABCDEeIFGH" && put({"I"}, Order::Backward, 2) == "ABCDIEeFGH"
              && put({"I"}, Order::Backward, 3) == "ABICDEeFGH",
          "so does a step backward");
    check(put({"A"}, Order::ToFront) == "BCDEeFGHIA" && put({"I"}, Order::ToBack) == "IABCDEeFGH",
          "a shape goes over or under everything");
    check(put({"C", "D"}, Order::Backward) == "ACDBEeFGHI" && put({"E", "e"}, Order::ToBack) == "EeABCDFGHI"
              && put({"H"}, Order::ToBack) == "FGHABCDEeI" && put({"H"}, Order::ToFront) == "ABCDEeIFGH"
              && put({"A", "I"}, Order::Backward) == "ABCDEeIFGH",
          "what is selected keeps its own order, and a frame takes its contents along");
    check(put({"F"}, Order::Forward, 3) == "ABCDEeGFHI" && put({"G"}, Order::ToBack) == "ABCDEeGFHI"
              && put({"F"}, Order::ToFront) == "ABCDEeGHFI" && put({"A", "F"}, Order::ToFront) == "BCDEeGHFIA",
          "what a frame holds moves among its contents");
    check(put({"H", "I"}, Order::Forward) == "ABCDEeFGHI" && put({"A", "B"}, Order::Forward) == "CDABEeFGHI",
          "what is selected never passes itself");
}

void orderingAgain() {
    SceneState start = stacked();
    start.selection = {"A"};
    const SceneState moved = act(start, OrderSelection{Order::Forward});
    check(find(moved, "A").json["index"].isNull() && version(moved, "A") == 2 && find(moved, "B") == find(start, "B"),
          "only what moved is numbered again");
    check(moved.selection == start.selection && moved.undo.size() == 1, "it stays selected");
    const SceneState back = act(moved, Undo{}), again = act(back, Redo{});
    check(order(back) == order(start) && find(back, "A").json["index"] == "a1" && order(again) == order(moved),
          "undo and redo restore the order");
    // As if Obsidian had numbered neither.
    const SceneState unnumbered = act(with(start, "A", "index", QJsonValue::Null), OrderSelection{Order::Forward});
    check(version(act(unnumbered, Undo{}), "A") == 3, "an open Obsidian takes a step back only when it is newer");
    SceneState top = start;
    top.selection = {"I"};
    check(act(top, OrderSelection{Order::ToFront}) == top && act(top, OrderSelection{Order::Forward}) == top
              && act(start, OrderSelection{Order::ToBack}) == start,
          "what is at an end already is no step to undo");
}

SceneState selecting(SceneState state, const ElementIds &ids) {
    state.selection = ids;
    return state;
}

void shaping() {
    const SceneState start = fixture();
    Style style;
    style.edges = "sharp";
    style.roughness = 2;
    style.arrowType = "sharp";
    style.startArrowhead = "bar";
    style.endArrowhead = "none";
    const auto added = [&](Shape shape) {
        return act(start, AddShape{shape, {0, 0}, {50, 30}, style}).scene.elements.last().json;
    };
    check(added(Shape::Rectangle)["roundness"].isNull() && added(Shape::Diamond)["roundness"].isNull()
              && added(Shape::Line)["roundness"].isNull() && added(Shape::Ellipse)["roughness"] == 2,
          "a new shape has the corners and the sloppiness chosen");
    const QJsonObject relative{{"type", 2}}, fixed{{"type", 3}}, arrow = added(Shape::Arrow);
    check(arrow["startArrowhead"] == "bar" && arrow["endArrowhead"].isNull() && arrow["roundness"].isNull()
              && arrow["elbowed"] == false,
          "a new arrow has the heads and the bends chosen");
    check(added(Shape::Line)["startArrowhead"].isNull(), "a line has none");

    SceneState all = start;
    for (const Element &element : start.scene.visible())
        all.selection.insert(element.id());
    const SceneState sharp = act(all, SetStyle{{{"edges", "sharp"}}});
    const SceneState round = act(sharp, SetStyle{{{"edges", "round"}}});
    const auto roundness = [](const SceneState &state, const char *id) -> QJsonValue {
        return find(state, id).json["roundness"];
    };
    check(!roundness(sharp, "Rect0001").isObject() && !roundness(sharp, "Line0001").isObject()
              && roundness(round, "Rect0001") == fixed && roundness(round, "Imag0001") == fixed
              && roundness(round, "Dmnd0001") == relative && roundness(round, "Line0001") == relative,
          "corners are rounded in the way Excalidraw rounds each type");
    const SceneState own = with(all, "Rect0001", "roundness", QJsonObject{{"type", 3}, {"value", 8}});
    check(find(act(own, SetStyle{{{"edges", "round"}}}), "Rect0001") == find(own, "Rect0001"),
          "round corners of a size of their own stay as they are");
    check(find(round, "Arrw0001") == find(start, "Arrw0001") && find(round, "Elps0001") == find(start, "Elps0001"),
          "arrows and ellipses have no corners");

    const SceneState headed = act(all, SetStyle{{{"startArrowhead", "circle"}, {"endArrowhead", "none"}}});
    check(changedKeys(find(start, "Arrw0001"), find(headed, "Arrw0001"))
                  == QStringList{"endArrowhead", "startArrowhead", "updated", "version", "versionNonce"}
              && find(headed, "Arrw0001").json["startArrowhead"] == "circle"
              && find(headed, "Arrw0001").json["endArrowhead"].isNull(),
          "an arrow takes a head at either end");
    check(find(headed, "Line0001") == find(start, "Line0001"), "a line takes none");
    const SceneState rough = act(all, SetStyle{{{"roughness", 2}}});
    check(changedKeys(find(headed, "Rect0001"), find(rough, "Rect0001"))
              == QStringList{"roughness", "seed", "updated", "version", "versionNonce"},
          "another sloppiness is drawn anew");
    check(find(rough, "Text0001") == find(start, "Text0001") && act(rough, SetStyle{{{"roughness", 2}}}) == rough,
          "a text has none, and the same choice changes nothing");
}

void readingShapes() {
    const SceneState round = act(selecting(fixture(), {"Rect0001", "Turn0001"}), SetStyle{{{"edges", "round"}}});
    const auto shown = [&](const ElementIds &ids, const QString &key) {
        return selecting(round, ids).selectionStyle().value(key);
    };
    check(shown({"Rect0001"}, "edges") == "round" && shown({"Rect0001", "Turn0001"}, "edges") == "round"
              && shown({"Arrw0001"}, "startArrowhead") == "none" && shown({"Arrw0001"}, "endArrowhead") == "triangle"
              && shown({"Arrw0001"}, "arrowType") == "round",
          "the selection tells its corners, bends and heads");
    check(shown({"Arrw0001"}, "edges").isUndefined() && shown({"Rect0001"}, "endArrowhead").isUndefined()
              && shown({"Line0001"}, "arrowType").isUndefined(),
          "but not those it cannot have");
}

void grouping() {
    const SceneState start = fixture();
    const SceneState chosen = selecting(with(start, "Rect0001", "index", "a1"), {"Dmnd0001", "Labl0001", "Rect0001"});
    check(chosen.canGroup() && !selecting(start, {"Labl0001", "Rect0001"}).canGroup() && !start.canGroup(),
          "a group needs two shapes; a label is part of one");
    const SceneState grouped = act(chosen, GroupSelection{});
    const auto groups = [&](const SceneState &state, const QString &id) {
        return find(state, id).json["groupIds"].toArray();
    };
    const QJsonArray group = groups(grouped, "Rect0001");
    check(group.size() == 1 && group[0].toString().size() == 8 && groups(grouped, "Labl0001") == group
              && groups(grouped, "Dmnd0001") == group && groups(grouped, "Elps0001").isEmpty(),
          "the members share a new group");
    QStringList first;
    for (const Element &element : grouped.scene.elements.mid(0, 5))
        first << element.id();
    check(first == QStringList{"Elps0001", "Rect0001", "Labl0001", "Dmnd0001", "Arrw0001"}
              && find(grouped, "Rect0001").json["index"].isNull(),
          "they come together where the topmost lies");
    check(selected(grouped, Select{{480, 20}, 2}) == chosen.selection, "a tap on one member selects them all");
    check(drawing(act(grouped, Undo{})) == drawing(chosen) && grouped.undo.size() == 1, "that is one step to undo");

    // Another seed gives the outer group another id.
    const SceneState outer =
        act(selecting(grouped, {"Dmnd0001", "Elps0001", "Labl0001", "Rect0001"}), GroupSelection{}, 8);
    check(groups(outer, "Rect0001").size() == 2 && groups(outer, "Rect0001")[0] == group[0]
              && groups(outer, "Elps0001") == QJsonArray{groups(outer, "Rect0001")[1]},
          "a group in a group stays the inner one");
    check(act(outer, GroupSelection{}) == outer, "one group is not grouped again");
    const SceneState apart = act(outer, UngroupSelection{});
    check(groups(apart, "Rect0001") == group && groups(apart, "Elps0001").isEmpty()
              && apart.selection == outer.selection,
          "ungrouping takes the outer group apart and keeps all selected");
    const SceneState ellipse = act(apart, Select{{300, 20}, 2});
    check(ellipse.selection == ElementIds{"Elps0001"} && !ellipse.canUngroup()
              && act(ellipse, UngroupSelection{}) == ellipse,
          "what left a group is selected alone");
    check(act(ellipse, Undo{}).selection == outer.selection, "undo selects the whole group again");
}

void groupingInFrames() {
    const SceneState start = framed();
    const auto grouped = [&](const ElementIds &ids) { return act(selecting(start, ids), GroupSelection{}); };
    check(frameOf(grouped({"Arrw0001", "Boxx0001", "Labl0001"}), "Boxx0001") == "Fram0001",
          "a group from one frame stays in it");
    const SceneState mixed = grouped({"Boxx0001", "Disk0001", "Labl0001"});
    check(find(mixed, "Boxx0001").json["frameId"].isNull() && frameOf(mixed, "Arrw0001") == "Fram0001",
          "a group from in and outside a frame leaves it");
    check(!selecting(start, {"Boxx0001", "Fram0001", "Labl0001"}).canGroup()
              && selecting(start, {"Disk0001", "Fram0001"}).canGroup(),
          "a frame is never grouped with what it holds");
    SceneState held = selecting(start, {"Disk0001", "Dott0001"});
    for (const char *id : {"Disk0001", "Dott0001"})
        held = with(with(held, id, "groupIds", QJsonArray{"g"}), id, "frameId", "Fram0001");
    const SceneState apart = act(held, UngroupSelection{});
    check(frameOf(apart, "Disk0001").isEmpty() && frameOf(apart, "Dott0001") == "Fram0001",
          "a member outside the frame leaves it with the group");
}

void locking() {
    const SceneState start = fixture();
    const Select diamond{{480, 20}, 2};
    const SceneState locked = act(act(start, diamond), LockSelection{});
    check(changedKeys(find(start, "Dmnd0001"), find(locked, "Dmnd0001"))
                  == QStringList{"locked", "updated", "version", "versionNonce"}
              && find(locked, "Dmnd0001").json["locked"] == true,
          "a lock is all that changes");
    check(locked.selection.empty() && locked.hasLocked() && !start.hasLocked(), "nothing stays selected");
    check(selected(locked, diamond).empty()
              && selected(locked, SelectInside{{{410, 10}, {550, 10}, {550, 110}, {410, 110}}}).empty()
              && act(locked, Erase{{{480, 20}}, 2}) == locked,
          "neither a tap, a loop nor the eraser reaches it");
    const SceneState both = act(act(locked, Select{{100, 60}, 2}), LockSelection{});
    check(find(both, "Labl0001").isLocked() && both.undo.size() == 2, "a label is locked with its shape");
    const SceneState open = act(both, UnlockAll{});
    check(open.selection == ElementIds{"Dmnd0001", "Labl0001", "Rect0001"} && !open.hasLocked()
              && find(open, "Dmnd0001").json["locked"] == false && open.undo.size() == 3,
          "unlocking selects all that was locked, in one step");
    check(act(open, Undo{}).selection.empty() && act(open, Undo{}).hasLocked(), "undo locks and leaves it again");
    check(act(open, UnlockAll{}) == open, "without a lock there is nothing to unlock");
    const SceneState unseen = with(with(start, "Imag0001", "type", "embeddable"), "Imag0001", "locked", true);
    check(!unseen.hasLocked() && act(unseen, UnlockAll{}) == unseen, "what is never drawn stays locked");
    check(!with(start, "Gone0001", "locked", true).hasLocked(), "what is deleted is not there to unlock");
    const SceneState held = with(framed(), "Boxx0001", "locked", true),
                     frame = act(act(held, frameEdge), LockSelection{});
    check(find(frame, "Arrw0001").isLocked() && find(frame, "Labl0001").isLocked()
              && !find(frame, "Disk0001").isLocked() && find(frame, "Boxx0001") == find(held, "Boxx0001"),
          "a frame is locked with what it holds");
}

void unlocking() {
    SceneState both = fixture();
    for (const char *id : {"Rect0001", "Labl0001", "Dmnd0001"})
        both = with(both, id, "locked", true);
    check(both.lockedAt({480, 20}, 2) == "Dmnd0001" && both.lockedAt({300, 20}, 2).isEmpty()
              && both.lockedAt({700, 700}, 2).isEmpty(),
          "a locked shape is found where it lies");
    const SceneState open = act(both, Unlock{both.lockedAt({100, 60}, 2)});
    check(open.selection == ElementIds{"Labl0001", "Rect0001"} && !find(open, "Labl0001").isLocked()
              && !find(open, "Rect0001").isLocked() && find(open, "Dmnd0001") == find(both, "Dmnd0001"),
          "it is unlocked with its label and selected, and others stay locked");
    check(drawing(act(open, Undo{})) == drawing(both) && open.undo.size() == 1, "that is one step to undo");
    check(act(both, Unlock{"Gone0001"}) == both, "what is deleted is not there to unlock");
    const SceneState unseen = with(with(fixture(), "Imag0001", "type", "embeddable"), "Imag0001", "locked", true);
    check(unseen.lockedAt(find(unseen, "Imag0001").box().center(), 2).isEmpty(), "what is never drawn is not found");
    const SceneState frame = act(act(act(framed(), frameEdge), LockSelection{}), Unlock{"Fram0001"});
    check(!frame.hasLocked() && frame.selection == ElementIds{"Fram0001"},
          "a frame is unlocked with what it holds and selected alone");
    const SceneState grouped =
        with(with(both, "Dmnd0001", "groupIds", QJsonArray{"group"}), "Elps0001", "groupIds", QJsonArray{"group"});
    check(act(grouped, Unlock{"Dmnd0001"}).selection == ElementIds{"Dmnd0001", "Elps0001"},
          "a shape is selected with its group");
}

// Two shapes with an arrow between them and a group of two.
SceneState scattered() {
    const Scene scene = parseScene(R"({"elements": [
        {"id": "A", "type": "rectangle", "width": 20, "height": 20},
        {"id": "B", "type": "rectangle", "x": 50, "y": 10, "width": 20, "height": 20, "groupIds": ["g"]},
        {"id": "C", "type": "ellipse", "x": 80, "y": 40, "width": 20, "height": 20, "groupIds": ["g"]},
        {"id": "D", "type": "ellipse", "x": 200, "y": 30, "width": 40, "height": 10},
        {"id": "E", "type": "arrow", "x": 20, "y": 10, "points": [[0, 0], [180, 25]],
         "startBinding": {"elementId": "A"}, "endBinding": {"elementId": "D"}}]})")
                            .value();
    return selecting({scene, {}, {}, {}}, {"A", "B", "C", "D", "E"});
}

void aligning() {
    const SceneState start = scattered();
    const auto corners = [](const SceneState &state) {
        QList<QPointF> corners;
        for (const char *id : {"A", "B", "C", "D"})
            corners << find(state, id).box().topLeft();
        return corners;
    };
    const auto aligned = [&](Qt::Orientation along, qreal at) { return act(start, AlignSelection{along, at}); };
    const SceneState left = aligned(Qt::Horizontal, 0);
    check(corners(left) == QList<QPointF>{{0, 0}, {0, 10}, {30, 40}, {0, 30}}, "left edges meet, a group as a whole");
    check(find(left, "E").points() == QList<QPointF>{{20, 10}, {0, 35}}, "an arrow between them follows");
    check(corners(aligned(Qt::Horizontal, 1)) == QList<QPointF>{{220, 0}, {190, 10}, {220, 40}, {200, 30}}
              && corners(aligned(Qt::Vertical, 0.5)) == QList<QPointF>{{0, 20}, {50, 5}, {80, 35}, {200, 25}},
          "so do right edges, and centres from top to bottom");
    check(left.undo.size() == 1 && act(left, AlignSelection{Qt::Horizontal, 0}) == left, "that is one step, once");
    const SceneState round = with(with(start, "A", "type", "diamond"), "A", "roundness", QJsonObject{{"type", 2}});
    check(corners(act(round, AlignSelection{Qt::Horizontal, 0})) == corners(left),
          "round corners line up where sharp ones would");
    check(start.alignable() == 3 && selecting(framed(), {"Disk0001", "Dott0001", "Fram0001"}).alignable() == 0,
          "a frame cannot be aligned");

    const DistributeSelection across{Qt::Horizontal};
    check(corners(act(start, across)) == QList<QPointF>{{0, 0}, {85, 10}, {115, 40}, {200, 30}}, "the gaps are even");
    check(act(act(with(start, "A", "width", 20.2), across), across).undo.size() == 1, "even gaps stay as they are");
    SceneState tight = start;
    for (const auto &[id, x, width] : {std::tuple{"A", 0, 100}, {"B", 10, 25}, {"C", 35, 25}, {"D", 50, 70}})
        tight = with(with(tight, id, "x", x), id, "width", width);
    check(corners(act(tight, across)) == QList<QPointF>{{0, 0}, {42.5, 10}, {67.5, 40}, {50, 30}},
          "without room the centres are evenly apart");
    check(corners(act(with(start, "D", "x", -10), across)) == QList<QPointF>{{-10, 0}, {50, 10}, {80, 40}, {10, 30}},
          "of two on one centre the lower comes first");
    check(act(selecting(tight, {"A", "B", "C"}), across).undo.isEmpty(), "two shapes have but one gap");
}

void flipping() {
    const SceneState start = fixture();
    const FlipSelection across{Qt::Horizontal};
    const auto flipped = [&](SceneState state, const ElementIds &ids) { return act(selecting(state, ids), across); };
    const auto spot = [](const SceneState &state, const char *end) {
        return find(state, "Arrw0001").json.value(end)["fixedPoint"].toArray();
    };
    const SceneState all = flipped(start, {"Arrw0001", "Elps0001", "Labl0001", "Rect0001"});
    check(find(all, "Rect0001").box() == QRectF(200, 20, 160, 80)
              && find(all, "Elps0001").box() == QRectF(20, 20, 120, 80)
              && find(all, "Labl0001").box().center().x() == 280,
          "shapes change sides with their labels");
    check(find(all, "Arrw0001").points() == QList<QPointF>{{200, 60}, {140, 60}}
              && spot(all, "startBinding") == QJsonArray{0, 0.5} && spot(all, "endBinding") == QJsonArray{1, 0.5},
          "an arrow keeps to the same spots of them");
    check(all.undo.size() == 1 && find(act(all, across), "Rect0001").box() == QRectF(20, 20, 160, 80),
          "that is one step, and another flip takes it back");
    const SceneState aside = with(start, "Labl0001", "x", 25), turned = with(aside, "Rect0001", "angle", M_PI_2);
    const SceneState alone = flipped(aside, {"Labl0001", "Rect0001"});
    check(find(alone, "Labl0001").box().x() == 25
              && isNear(centreOf(flipped(turned, {"Labl0001", "Rect0001"}), "Labl0001"), {110, 60}),
          "a label stays where it is aligned");
    const SceneState far = flipped(start, {"Dmnd0001", "Labl0001", "Rect0001"});
    check(find(alone, "Arrw0001").points() == find(start, "Arrw0001").points()
              && find(far, "Arrw0001").points() == QList<QPointF>{{380, 60}, {240, 60}}
              && spot(far, "startBinding") == QJsonArray{0, 0.5},
          "an arrow from a flipped shape leaves on the nearer side");
    const SceneState labelled = with(start, "Labl0001", "containerId", "Arrw0001");
    const Element arrow = find(flipped(labelled, {"Arrw0001", "Labl0001"}), "Arrw0001");
    check(arrow.startArrowhead() == "triangle" && arrow.endArrowhead().isEmpty()
              && arrow.points() == find(start, "Arrw0001").points(),
          "an arrow between shapes only swaps its heads");
    const SceneState whole = flipped(labelled, {"Arrw0001", "Elps0001", "Labl0001", "Rect0001"});
    check(isNear(centreOf(whole, "Labl0001"), {280, 60}), "its label goes to the mirrored spot");
    check(find(flipped(start, {"Arrw0001", "Dmnd0001"}), "Arrw0001").json["startBinding"].isNull(),
          "flipped with others it lets go of those that stay");
    const SceneState image = act(flipped(start, {"Imag0001"}), FlipSelection{Qt::Vertical});
    check(find(image, "Imag0001").json["scale"].toArray() == QJsonArray{-1, -1}, "an image is mirrored");
    const qreal angle = find(start, "Turn0001").angle();
    check(angle > 0 && qFuzzyCompare(find(flipped(start, {"Turn0001"}), "Turn0001").angle(), 2 * M_PI - angle),
          "a turned shape leans the other way");
    const SceneState frame = flipped(framed(), {"Fram0001"});
    check(find(frame, "Boxx0001").box().x() == 220 && find(frame, "Fram0001").box().x() == 100,
          "a frame flips what it holds");
    check(find(frame, "Arrw0001").json["startBinding"].isObject()
              && find(frame, "Arrw0001").json["endBinding"].isNull(),
          "an arrow in it lets go of a shape outside only");
    const SceneState beside = flipped(with(framed(), "Arrw0001", "frameId", {}), {"Arrw0001", "Fram0001"});
    check(find(beside, "Arrw0001").json["startBinding"].isObject(), "one beside it keeps a shape inside");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    adding();
    erasing();
    travelling();
    selecting();
    toggling();
    styling();
    reading();
    moving();
    movingTurnedArrows();
    movingArrowLabels();
    resizing();
    resizingTurned();
    turning();
    turningSeveral();
    deleting();
    movingFrames();
    addingFrames();
    addingFramesAroundGroups();
    namingFrames();
    joiningFrames();
    joiningFramesInGroups();
    resizingFrames();
    deletingFrames();
    duplicating();
    duplicatingTogether();
    pasting();
    pastingFrames();
    ordering();
    orderingAgain();
    shaping();
    readingShapes();
    aligning();
    flipping();
    grouping();
    groupingInFrames();
    locking();
    unlocking();
    return failures ? 1 : 0;
}

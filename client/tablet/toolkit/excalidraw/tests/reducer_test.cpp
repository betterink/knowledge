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
    return {parseScene(QString::fromUtf8(file.readAll())).value()};
}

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

} // namespace

int main() {
    adding();
    return failures ? 1 : 0;
}

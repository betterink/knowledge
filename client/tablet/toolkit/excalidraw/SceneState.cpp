#include "SceneState.h"
#include "SceneGeometry.h"
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QRandomGenerator>
#include <algorithm>
#include <climits>
#include <cmath>

namespace excalidraw {
namespace {

constexpr qsizetype undoLimit = 100;

// Dates what an edit touches, as Excalidraw's merge expects.
struct Stamp {
    qint64 epochMs;
    QRandomGenerator random;

    int number() { return random.bounded(1, INT_MAX); }
    void touch(Element &element) {
        element.json["version"] = element.json["version"].toInt() + 1;
        element.json["versionNonce"] = number();
        element.json["updated"] = epochMs;
    }
    // Obsidian's plugin rewrites ids that are not 8 letters or digits.
    QString id(const Scene &scene) {
        const QString letters = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
        QString id;
        for (int i = 0; i < 8; ++i)
            id += letters[random.bounded(int(letters.size()))];
        const bool taken = std::any_of(scene.elements.begin(), scene.elements.end(),
                                       [&](const Element &element) { return element.id() == id; });
        return taken ? this->id(scene) : id;
    }
};

// A merge keeps elements that are missing, so deleted ones stay.
void remove(Element &element, Stamp &stamp) {
    element.json["isDeleted"] = true;
    stamp.touch(element);
}

// Every key Excalidraw gives a new element of any type.
QJsonObject created(const char *type, const QRectF &box, const Style &style, const Scene &scene, Stamp &stamp) {
    return {{"id", stamp.id(scene)},
            {"type", type},
            {"x", box.x()},
            {"y", box.y()},
            {"width", box.width()},
            {"height", box.height()},
            {"angle", 0},
            {"strokeColor", style.strokeColor},
            {"backgroundColor", style.backgroundColor},
            {"fillStyle", "solid"},
            {"strokeWidth", style.strokeWidth},
            {"strokeStyle", style.strokeStyle},
            {"roughness", 0},
            {"opacity", 100},
            {"groupIds", QJsonArray()},
            {"frameId", QJsonValue::Null},
            {"index", QJsonValue::Null},
            {"roundness", QJsonValue::Null},
            {"seed", stamp.number()},
            {"version", 1},
            {"versionNonce", stamp.number()},
            {"isDeleted", false},
            {"boundElements", QJsonValue::Null},
            {"updated", stamp.epochMs},
            {"created", stamp.epochMs},
            {"link", QJsonValue::Null},
            {"locked", false}};
}

// Excalidraw starts such an element at its first point.
void setPoints(QJsonObject &json, const QList<QPointF> &points) {
    const QPointF origin = points.first();
    const QRectF bounds = QPolygonF(points).boundingRect();
    QJsonArray relative;
    for (const QPointF point : points)
        relative.append(QJsonArray{point.x() - origin.x(), point.y() - origin.y()});
    json["x"] = origin.x();
    json["y"] = origin.y();
    json["width"] = bounds.width();
    json["height"] = bounds.height();
    json["points"] = relative;
}

void apply(SceneState &state, const AddFreedraw &ink, Stamp &stamp) {
    if (ink.points.isEmpty()) return;
    QList<QPointF> points = ink.points;
    QList<qreal> pressures = ink.pressures;
    if (points.size() == 1) {
        // Excalidraw drops ink of one point, so its dots have two.
        points.append(points.first() + QPointF(0.0001, 0.0001));
        pressures += pressures;
    }
    QJsonObject json = created("freedraw", {}, ink.style, state.scene, stamp);
    setPoints(json, points);
    QJsonArray recorded;
    for (const qreal pressure : std::as_const(pressures))
        recorded.append(pressure);
    json["pressures"] = recorded;
    json["simulatePressure"] = pressures.isEmpty();
    json["strokeOptions"] = QJsonObject{{"variability", "variable"}, {"streamline", 0.2}};
    state.scene.elements.append({json});
}

void apply(SceneState &state, const AddShape &added, Stamp &stamp) {
    if (added.from == added.to) return;
    static const QHash<Shape, const char *> types{{Shape::Rectangle, "rectangle"},
                                                  {Shape::Ellipse, "ellipse"},
                                                  {Shape::Diamond, "diamond"},
                                                  {Shape::Line, "line"},
                                                  {Shape::Arrow, "arrow"}};
    QJsonObject json =
        created(types[added.shape], QRectF(added.from, added.to).normalized(), added.style, state.scene, stamp);
    if (added.shape != Shape::Ellipse)
        json["roundness"] = QJsonObject{{"type", added.shape == Shape::Rectangle ? 3 : 2}};
    if (added.shape == Shape::Line || added.shape == Shape::Arrow) {
        setPoints(json, {added.from, added.to});
        for (const char *key : {"startBinding", "endBinding", "startArrowhead", "endArrowhead"})
            json[key] = QJsonValue::Null;
    }
    if (added.shape == Shape::Line) json["polygon"] = false;
    if (added.shape == Shape::Arrow) {
        json["endArrowhead"] = "arrow";
        json["elbowed"] = false;
    }
    state.scene.elements.append({json});
}

void apply(SceneState &state, const Erase &erase, Stamp &stamp) {
    const QList<Element> visible = state.scene.visible();
    ElementIds touched;
    for (const Element &element : visible)
        if (element.isEditable() && touches(element, erase.path, erase.radius)) touched.insert(element.id());
    touched = withCompanions(visible, touched);
    for (Element &element : state.scene.elements)
        if (touched.count(element.id()) && !element.isDeleted()) remove(element, stamp);
}

// The element without what every edit changes.
QJsonObject content(const Element &element) {
    QJsonObject json = element.json;
    for (const char *key : {"version", "versionNonce", "updated"})
        json.remove(key);
    return json;
}

// Takes the last of from, under newer versions, as a merge ignores older ones.
void travel(SceneState &state, QList<Scene> &from, QList<Scene> &to, Stamp &stamp) {
    if (from.isEmpty()) return;
    to.append(state.scene);
    QHash<QString, Element> wanted;
    for (const Element &element : from.takeLast().elements)
        wanted.insert(element.id(), element);
    for (Element &element : state.scene.elements) {
        const auto found = wanted.constFind(element.id());
        if (found == wanted.constEnd()) {
            if (!element.isDeleted()) remove(element, stamp);
        } else if (*found != element && content(*found) != content(element)) {
            const QJsonValue version = element.json["version"];
            element = *found;
            element.json["version"] = version;
            stamp.touch(element);
        }
    }
}

void apply(SceneState &state, const Undo &, Stamp &stamp) { travel(state, state.undo, state.redo, stamp); }

void apply(SceneState &state, const Redo &, Stamp &stamp) { travel(state, state.redo, state.undo, stamp); }

} // namespace

SceneState reduce(SceneState state, const SceneAction &action) {
    const Scene before = state.scene;
    Stamp stamp{action.epochMs, QRandomGenerator(action.seed)};
    std::visit([&](const auto &edit) { apply(state, edit, stamp); }, action.edit);
    const bool travelled = std::holds_alternative<Undo>(action.edit) || std::holds_alternative<Redo>(action.edit);
    if (travelled || state.scene == before) return state;
    state.redo.clear();
    state.undo.append(before);
    if (state.undo.size() > undoLimit) state.undo.removeFirst();
    return state;
}

} // namespace excalidraw

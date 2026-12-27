#include "SceneState.h"
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QRandomGenerator>
#include <algorithm>
#include <climits>
#include <cmath>

namespace excalidraw {
namespace {

// The time and chance one edit uses.
struct Stamp {
    qint64 epochMs;
    QRandomGenerator random;

    int number() { return random.bounded(1, INT_MAX); }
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

} // namespace

SceneState reduce(SceneState state, const SceneAction &action) {
    Stamp stamp{action.epochMs, QRandomGenerator(action.seed)};
    std::visit([&](const auto &edit) { apply(state, edit, stamp); }, action.edit);
    return state;
}

} // namespace excalidraw

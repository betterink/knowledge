#include "SceneState.h"
#include "SceneBinding.h"
#include "SceneCrop.h"
#include "SceneElbow.h"
#include "SceneGeometry.h"
#include "ScenePainter.h"
#include "SceneSnap.h"
#include "SceneText.h"
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QRandomGenerator>
#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>
#include <utility>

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

// Takes a value in the words of Style.
void restyle(Element &element, const QString &key, const QJsonValue &value) {
    if (element.style(key) == value) return;
    if (key == "arrowType") element.json["elbowed"] = value == "elbow";
    if (key == "edges" || key == "arrowType") {
        // Excalidraw's numbers for corners of a fixed and of a relative size.
        const bool isFixed = element.type() == ElementType::Rectangle || element.type() == ElementType::Image;
        element.json["roundness"] = value == "round" ? QJsonObject{{"type", isFixed ? 3 : 2}} : QJsonValue();
    } else {
        element.json[key] = value == "none" ? QJsonValue() : value;
    }
}

bool isElbowed(const Element &arrow) { return arrow.json["elbowed"].toBool(); }

// A merge keeps elements that are missing, so deleted ones stay.
void remove(Element &element, Stamp &stamp) {
    element.json["isDeleted"] = true;
    stamp.touch(element);
}

const char *bindingKey(bool isStart) { return isStart ? "startBinding" : "endBinding"; }

// The shape an arrow's end is bound to, or empty.
QString boundTo(const Element &arrow, bool isStart) {
    return arrow.json.value(bindingKey(isStart))["elementId"].toString();
}

// Cuts what ties an element to these arrows, labels and shapes.
void forget(Element &element, const ElementIds &ids, Stamp &stamp) {
    const QJsonObject before = element.json;
    for (const bool isStart : {true, false})
        if (ids.count(boundTo(element, isStart))) element.json[bindingKey(isStart)] = QJsonValue::Null;
    const QJsonArray bound = before["boundElements"].toArray();
    QJsonArray kept;
    for (const QJsonValue &each : bound)
        if (!ids.count(each["id"].toString())) kept.append(each);
    if (kept.size() != bound.size()) element.json["boundElements"] = kept;
    if (element.json != before) stamp.touch(element);
}

// As in Excalidraw, what stays lets go of them.
void remove(Scene &scene, const ElementIds &ids, Stamp &stamp) {
    for (Element &element : scene.elements)
        if (!element.isDeleted()) ids.count(element.id()) ? remove(element, stamp) : forget(element, ids, stamp);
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
            {"fillStyle", style.fillStyle},
            {"strokeWidth", style.strokeWidth},
            {"strokeStyle", style.strokeStyle},
            {"roughness", style.roughness},
            {"opacity", style.opacity},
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

QHash<QString, Element> byId(const QList<Element> &elements) {
    QHash<QString, Element> known;
    for (const Element &element : elements)
        known.insert(element.id(), element);
    return known;
}

// A label goes with its shape, and a shape with its group.
QString unitOf(const Element &element, const QHash<QString, Element> &known) {
    const Element shape = known.value(element.containerId(), element);
    return shape.groupId().isEmpty() ? shape.id() : shape.groupId();
}

// Frames take in what lies inside and let go of what left.
void reframe(Scene &scene, const ElementIds &ids, Stamp &stamp) {
    const QList<Element> visible = scene.visible();
    QList<Element> frames;
    std::copy_if(visible.begin(), visible.end(), std::back_inserter(frames),
                 [](const Element &element) { return element.type() == ElementType::Frame; });
    if (frames.isEmpty()) return;
    const QHash<QString, Element> containers = byId(visible);
    const ElementIds whole = withCompanions(visible, ids);
    QHash<QString, QList<Element>> units;
    for (const Element &element : visible)
        if (whole.count(element.id()) && element.type() != ElementType::Frame
            && !containers.contains(element.containerId()))
            units[unitOf(element, containers)].append(element);
    QHash<QString, QString> around;
    for (auto unit = units.cbegin(); unit != units.cend(); ++unit)
        around.insert(unit.key(), frameAround(frames, unit.value()));
    for (Element &element : scene.elements) {
        if (!whole.count(element.id()) || element.isDeleted() || element.type() == ElementType::Frame) continue;
        const QString frame = around.value(unitOf(element, containers));
        if (frame == element.frameId()) continue;
        element.json["frameId"] = frame.isEmpty() ? QJsonValue() : frame;
        stamp.touch(element);
    }
}

void add(Scene &scene, const QJsonObject &json, Stamp &stamp) {
    scene.elements.append({json});
    reframe(scene, {json["id"].toString()}, stamp);
}

// The place of a visible element, or -1.
qsizetype indexOf(const Scene &scene, const QString &id) {
    const auto found = std::find_if(scene.elements.begin(), scene.elements.end(),
                                    [&](const Element &each) { return each.id() == id && !each.isDeleted(); });
    return found == scene.elements.end() ? -1 : found - scene.elements.begin();
}

// Lets a shape forget a label or an arrow.
void unbind(Scene &scene, const QString &shape, const QString &id, Stamp &stamp) {
    if (const qsizetype index = indexOf(scene, shape); index >= 0) forget(scene.elements[index], {id}, stamp);
}

// An arrow's points where they show.
QPolygonF shownPoints(const Element &arrow) { return arrow.rotation().map(QPolygonF(arrow.points())); }

// Binds an arrow's end to this shape, or to none.
void attach(Scene &scene, Element &arrow, bool isStart, const std::optional<Element> &shape, Stamp &stamp) {
    const QString left = boundTo(arrow, isStart);
    QPolygonF points = shownPoints(arrow);
    if (isStart) std::reverse(points.begin(), points.end());
    arrow.json[bindingKey(isStart)] = !shape             ? QJsonValue()
                                      : isElbowed(arrow) ? elbowBindingTo(*shape, points.last())
                                                         : bindingTo(*shape, points[points.size() - 2], points.last());
    const bool isKept = left == boundTo(arrow, isStart) || left == boundTo(arrow, !isStart);
    if (!isKept) unbind(scene, left, arrow.id(), stamp);
    if (!shape) return;
    Element &container = scene.elements[indexOf(scene, shape->id())];
    QJsonArray bound = container.json["boundElements"].toArray();
    const QJsonObject own{{"id", arrow.id()}, {"type", "arrow"}};
    if (bound.contains(own)) return;
    bound.append(own);
    container.json["boundElements"] = bound;
    stamp.touch(container);
}

// Binds an arrow's end to the shape it lies on, or to none.
void land(Scene &scene, Element &arrow, bool isStart, qreal reach, Stamp &stamp) {
    const QPolygonF points = shownPoints(arrow);
    const auto find = isElbowed(arrow) ? elbowBindableAt : bindableAt;
    std::optional<Element> shape = find(scene.visible(), isStart ? points.first() : points.last(), reach);
    // As in Excalidraw, an arrow of two points never goes from a shape to itself.
    if (shape && points.size() == 2 && shape->id() == boundTo(arrow, !isStart)) shape.reset();
    attach(scene, arrow, isStart, shape, stamp);
}

// Leads an elbow arrow anew around the shapes it is bound to, some of them just resized.
void reroute(const Scene &scene, Element &arrow, const ElementIds &resized = {}) {
    QJsonObject &json = arrow.json;
    const QPolygonF points = shownPoints(arrow);
    const auto endAt = [&](bool isStart) {
        ElbowEnd end{
            isStart ? points.first() : points.last(), {}, json[isStart ? "startArrowhead" : "endArrowhead"].isString()};
        const qsizetype shape = indexOf(scene, boundTo(arrow, isStart));
        if (shape < 0) return end;
        end.shape = scene.elements[shape];
        const QJsonValue binding = json.value(bindingKey(isStart));
        // Older drawings lack the point, and Excalidraw then drops the binding.
        const bool hasPoint = binding["fixedPoint"].isArray();
        if (hasPoint) end.at = boundPoint(*end.shape, binding);
        // The gap does not grow with the shape.
        if (hasPoint && !resized.count(end.shape->id())) return end;
        QJsonObject own = binding.toObject();
        own["fixedPoint"] = elbowBindingTo(*end.shape, end.at)["fixedPoint"];
        json[bindingKey(isStart)] = own;
        end.at = boundPoint(*end.shape, own);
        return end;
    };
    const ElbowEnd start = endAt(true), end = endAt(false);
    json["angle"] = 0;
    const bool wasSpecial = json["startIsSpecial"].toBool();
    const auto way = elbowRouteAlong({points, wasSpecial, json["endIsSpecial"].toBool()}, start, end);
    QJsonArray fixed = json["fixedSegments"].toArray();
    if (fixed.isEmpty() || !way) {
        setPoints(json, elbowRoute(start, end));
        for (const char *key : {"fixedSegments", "startIsSpecial", "endIsSpecial"})
            json[key] = QJsonValue::Null;
        return;
    }
    setPoints(json, way->points);
    // Excalidraw counts them by their last point.
    for (QJsonValueRef each : fixed) {
        const int index = each.toObject()["index"].toInt() + way->isStartSpecial - wasSpecial;
        each = QJsonObject{{"index", index}, {"start", json["points"][index - 1]}, {"end", json["points"][index]}};
    }
    json["fixedSegments"] = fixed;
    json["startIsSpecial"] = way->isStartSpecial;
    json["endIsSpecial"] = way->isEndSpecial;
}

// As in Excalidraw, what becomes or was an elbow arrow keeps only its ends.
void rebend(Scene &scene, Element &arrow, Stamp &stamp) {
    const QPolygonF points = shownPoints(arrow);
    if (points.size() < 2) return;
    arrow.json["angle"] = 0;
    setPoints(arrow.json, {points.first(), points.last()});
    for (const bool isStart : {true, false})
        if (const qsizetype shape = indexOf(scene, boundTo(arrow, isStart)); shape >= 0)
            attach(scene, arrow, isStart, scene.elements[shape], stamp);
        else if (isElbowed(arrow)) land(scene, arrow, isStart, 0, stamp);
    if (isElbowed(arrow)) return reroute(scene, arrow);
    for (const char *key : {"fixedSegments", "startIsSpecial", "endIsSpecial"})
        arrow.json.remove(key);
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
    add(state.scene, json, stamp);
}

// As in Excalidraw, a box without a width or height is nothing.
bool isFlat(QPointF from, QPointF to) { return QRectF(from, to).normalized().isEmpty(); }

void apply(SceneState &state, const AddShape &added, Stamp &stamp) {
    const bool isLinear = added.shape == Shape::Line || added.shape == Shape::Arrow;
    if (isLinear ? added.from == added.to : isFlat(added.from, added.to)) return;
    static const QHash<Shape, const char *> types{{Shape::Rectangle, "rectangle"},
                                                  {Shape::Ellipse, "ellipse"},
                                                  {Shape::Diamond, "diamond"},
                                                  {Shape::Line, "line"},
                                                  {Shape::Arrow, "arrow"}};
    Element element{
        created(types[added.shape], QRectF(added.from, added.to).normalized(), added.style, state.scene, stamp)};
    QJsonObject &json = element.json;
    if (added.seed) json["seed"] = *added.seed;
    if (isLinear) {
        setPoints(json, {added.from, added.to});
        for (const char *key : {"startBinding", "endBinding", "startArrowhead", "endArrowhead"})
            json[key] = QJsonValue::Null;
    }
    if (added.shape == Shape::Line) json["polygon"] = false;
    if (added.shape == Shape::Arrow) {
        restyle(element, "startArrowhead", added.style.startArrowhead);
        restyle(element, "endArrowhead", added.style.endArrowhead);
        json["elbowed"] = false;
        restyle(element, "arrowType", added.style.arrowType);
        for (const bool isStart : {true, false})
            land(state.scene, element, isStart, added.reach, stamp);
        if (isElbowed(element)) reroute(state.scene, element);
    } else if (added.shape != Shape::Ellipse) restyle(element, "edges", added.style.edges);
    add(state.scene, json, stamp);
}

void apply(SceneState &state, const AddFrame &added, Stamp &stamp) {
    if (isFlat(added.from, added.to)) return;
    // Every frame of Excalidraw's looks like this.
    Style style{"#bbb", "transparent", 2};
    style.opacity = added.opacity;
    QJsonObject json = created("frame", QRectF(added.from, added.to).normalized(), style, state.scene, stamp);
    json["name"] = QJsonValue::Null;
    const QList<Element> visible = state.scene.visible();
    ElementIds inside;
    for (const Element &element : visible)
        if (!frameAround({{json}}, {element}).isEmpty()) inside.insert(element.id());
    state.scene.elements.append({json});
    // Those inside another frame stay there.
    reframe(state.scene, withCompanions(visible, inside), stamp);
}

void apply(SceneState &state, const Erase &erase, Stamp &stamp) {
    const QList<Element> visible = state.scene.visible();
    ElementIds touched;
    for (const Element &element : visible) {
        if (!erase.shown.isNull() && !erase.shown.intersects(paintedBounds(element))) continue;
        if (element.isEditable() && touches(element, erase.path, erase.radius)) touched.insert(element.id());
    }
    remove(state.scene, withFrameContents(visible, withCompanions(visible, touched)), stamp);
}

// The topmost element there that is locked or not, or empty.
QString topAt(const QList<Element> &visible, QPointF point, qreal radius, bool isLocked) {
    const auto top = std::find_if(visible.rbegin(), visible.rend(), [&](const Element &element) {
        if (element.type() == ElementType::Unknown || element.isLocked() != isLocked) return false;
        // As in Excalidraw, a name is part of its frame.
        return touches(element, {point}, radius)
               || (element.type() == ElementType::Frame && touches(nameOf(element), {point}, radius));
    });
    return top == visible.rend() ? QString() : top->id();
}

// The topmost element there with its companions, or nothing.
ElementIds idsAt(const Scene &scene, QPointF point, qreal radius) {
    const QList<Element> visible = scene.visible();
    const QString top = topAt(visible, point, radius, false);
    return top.isEmpty() ? ElementIds() : withCompanions(visible, {top});
}

void apply(SceneState &state, const Select &select, Stamp &) {
    state.selection = idsAt(state.scene, select.point, select.radius);
    state.point.reset();
}

void apply(SceneState &state, const ToggleSelect &toggle, Stamp &) {
    for (const QString &id : idsAt(state.scene, toggle.point, toggle.radius))
        if (!state.selection.erase(id)) state.selection.insert(id);
}

void apply(SceneState &state, const SelectInside &select, Stamp &) {
    const QList<Element> visible = state.scene.visible();
    ElementIds inside;
    for (const Element &element : visible)
        if (element.isEditable() && encircles(select.loop, element)) inside.insert(element.id());
    state.selection = withCompanions(visible, inside);
}

void apply(SceneState &state, const ClearSelection &, Stamp &) { state.selection.clear(); }

// From 0 to a full turn; upright is exactly 0.
qreal normalized(qreal angle) {
    const qreal turn = 2 * M_PI, rest = std::fmod(angle, turn), turned = rest < 0 ? rest + turn : rest;
    return std::min(turned, turn - turned) < 1e-9 ? 0 : turned;
}

void place(Element &element, const QTransform &by) {
    QJsonObject &json = element.json;
    const QPointF origin = by.map(QPointF(json["x"].toDouble(), json["y"].toDouble()));
    if (by.type() > QTransform::TxTranslate) {
        if (const QList<QPointF> points = element.points(); !points.isEmpty())
            return setPoints(json, by.map(QPolygonF(points)));
        json["width"] = json["width"].toDouble() * by.m11();
        json["height"] = json["height"].toDouble() * by.m22();
        if (element.type() == ElementType::Text) json["fontSize"] = element.fontSize() * by.m22();
    }
    json["x"] = origin.x();
    json["y"] = origin.y();
}

void turn(Element &element, const QTransform &by, qreal angle) {
    // Excalidraw keeps the angle of elbow arrows.
    if (isElbowed(element)) return setPoints(element.json, by.map(QPolygonF(element.points())));
    const QPointF centre = element.box().center(), shift = by.map(centre) - centre;
    place(element, QTransform::fromTranslate(shift.x(), shift.y()));
    element.json["angle"] = normalized(element.angle() + angle);
}

// Resizes a turned element along its own sides.
void stretch(Element &element, const QTransform &by) {
    const QTransform turned = element.rotation();
    place(element, turned * by * turned.inverted());
    // It turns about its new centre from now on.
    const QPointF centre = element.box().center(), shift = turned.map(centre) - centre;
    place(element, QTransform::fromTranslate(shift.x(), shift.y()));
}

// Words change sides but stay readable.
void mirror(Element &element, const QTransform &by) {
    QJsonObject &json = element.json;
    if (const QList<QPointF> points = element.points(); !points.isEmpty()) {
        setPoints(json, by.map(QPolygonF(points)));
    } else {
        const QPointF centre = element.box().center(), shift = by.map(centre) - centre;
        place(element, QTransform::fromTranslate(shift.x(), shift.y()));
    }
    json["angle"] = normalized(-element.angle());
    if (element.type() != ElementType::Image) return;
    const QJsonValue scale = json.value("scale");
    json["scale"] = QJsonArray{scale[0].toDouble(1) * by.m11(), scale[1].toDouble(1) * by.m22()};
}

// Keeps an arrow at the same spot of a mirrored shape.
void mirrorBinding(Element &arrow, const char *end, const QTransform &by) {
    QJsonObject binding = arrow.json.value(end).toObject();
    if (binding.isEmpty()) return;
    const QJsonValue spot = binding.value("fixedPoint"), focus = binding.value("focus");
    const qreal x = spot[0].toDouble(), y = spot[1].toDouble();
    if (spot.isArray()) binding["fixedPoint"] = QJsonArray{by.m11() < 0 ? 1 - x : x, by.m22() < 0 ? 1 - y : y};
    if (focus.isDouble()) binding["focus"] = -focus.toDouble();
    arrow.json[end] = binding;
}

// Turning is about the centre, which moves with the points.
void showPoints(Element &line, const QPolygonF &shown) {
    const QTransform turn = QTransform().rotateRadians(line.angle());
    setPoints(line.json, turn.inverted().map(shown));
    const QPointF centre = line.box().center();
    place(line, QTransform::fromTranslate(turn.map(centre).x() - centre.x(), turn.map(centre).y() - centre.y()));
}

void moveEnd(Element &arrow, bool isStart, const QTransform &by) {
    QPolygonF shown = shownPoints(arrow);
    QPointF &end = isStart ? shown.first() : shown.last();
    end = by.map(end);
    showPoints(arrow, shown);
}

// Where a label dragged along its arrow belongs.
QPointF pointAlong(const Element &arrow, qreal share) {
    const QPainterPath path = arrow.outline();
    return path.pointAtPercent(path.percentAtLength(std::clamp(share, 0., 1.) * path.length()));
}

// Takes what lies on a shape to the same spot once it is mirrored.
QTransform sameSpot(const Element &shape, const QTransform &by) {
    Element mirrored = shape;
    mirror(mirrored, by);
    const QPointF shift = mirrored.box().center() - shape.box().center();
    return shape.rotation().inverted() * QTransform::fromTranslate(shift.x(), shift.y()) * mirrored.rotation();
}

// The end takes the side of a mirrored shape that is nearer.
void follow(Element &arrow, bool isStart, const QHash<QString, Element> &shapes, const QTransform &by) {
    if (by.determinant() > 0) return moveEnd(arrow, isStart, by);
    const auto length = [](const QList<QPointF> &points) { return QLineF(points.first(), points.last()).length(); };
    const char *end = isStart ? "startBinding" : "endBinding";
    Element same = arrow;
    moveEnd(same, isStart, sameSpot(shapes[arrow.json.value(end)["elementId"].toString()], by));
    moveEnd(arrow, isStart, by);
    if (length(same.points()) <= length(arrow.points())) arrow = same;
    else mirrorBinding(arrow, end, by);
}

// Gives an element its place after a change of the scene.
using Put = std::function<void(Element &element, const QTransform &by)>;

void move(Element &element, const ElementIds &ids, const QTransform &by, const Put &put) {
    if (by.determinant() > 0) return put(element, by);
    mirror(element, by);
    for (const char *end : {"startBinding", "endBinding"})
        if (ids.count(element.json.value(end)["elementId"].toString())) mirrorBinding(element, end, by);
}

// By id, as they were and as they are.
using Changed = QHash<QString, std::pair<Element, Element>>;

// Labels dragged along these arrows stay at the same share of them.
void carryLabels(Scene &scene, const Changed &changed, Stamp &stamp) {
    for (Element &label : scene.elements) {
        const QJsonValue share = label.json.value("labelPosition");
        const auto arrow = changed.constFind(label.containerId());
        if (label.isDeleted() || !share.isDouble() || arrow == changed.constEnd()) continue;
        const QPointF shift = pointAlong(arrow->second, share.toDouble()) - pointAlong(arrow->first, share.toDouble());
        place(label, QTransform::fromTranslate(shift.x(), shift.y()));
        stamp.touch(label);
    }
}

// Leads elbow arrows, given as they were, around shapes as these lie now.
void rerouteAll(Scene &scene, const QHash<QString, Element> &arrows, const ElementIds &ids, const QTransform &by,
                Changed &followed, Stamp &stamp) {
    const bool isResize =
        by.determinant() > 0 && (by.type() == QTransform::TxScale || by.type() == QTransform::TxShear);
    for (Element &arrow : scene.elements) {
        if (!arrows.contains(arrow.id())) continue;
        // The label of a selected arrow has moved along already.
        const Element before = arrows[arrow.id()], led = ids.count(arrow.id()) ? arrow : before;
        const auto isCarried = [&](bool isStart) {
            const QString shape = boundTo(arrow, isStart);
            return ids.count(shape.isEmpty() ? arrow.id() : shape) > 0;
        };
        if (by.type() > QTransform::TxTranslate || !isCarried(true) || !isCarried(false))
            reroute(scene, arrow, isResize ? ids : ElementIds());
        if (arrow != led) followed.insert(arrow.id(), {led, arrow});
        if (arrow != before) stamp.touch(arrow);
    }
}

// Those in reframed may end up in another frame.
void transform(Scene &scene, const ElementIds &ids, const QTransform &by, const ElementIds &reframed, Stamp &stamp,
               const Put &put = place) {
    if (by.isIdentity()) return;
    const auto isBound = [&](const Element &arrow, const char *end) {
        return ids.count(arrow.json[end]["elementId"].toString()) > 0;
    };
    const QHash<QString, Element> known = by.determinant() < 0 ? byId(scene.visible()) : QHash<QString, Element>();
    Changed followed;
    QHash<QString, Element> bent;
    for (Element &element : scene.elements) {
        if (element.isDeleted()) continue;
        const Element before = element;
        const bool isSelected = ids.count(element.id()) > 0;
        const bool start = isBound(element, "startBinding"), end = isBound(element, "endBinding");
        if (isSelected || (start && end)) move(element, ids, by, put);
        else if ((start || end) && !element.points().isEmpty()) follow(element, start, known, by);
        else continue;
        if (isElbowed(element) && element.points().size() > 1) {
            bent.insert(element.id(), before);
            continue;
        }
        stamp.touch(element);
        if (!isSelected) followed.insert(element.id(), {before, element});
    }
    rerouteAll(scene, bent, ids, by, followed, stamp);
    carryLabels(scene, followed, stamp);
    reframe(scene, reframed, stamp);
}

// Selected arrows that left a shape that did not move let go of it.
void letGoBeside(SceneState &state, const ElementIds &moved, qreal reach, Stamp &stamp) {
    Scene &scene = state.scene;
    for (Element &arrow : scene.elements) {
        if (!state.selection.count(arrow.id()) || arrow.isDeleted() || isElbowed(arrow)) continue;
        const QPolygonF points = shownPoints(arrow);
        for (const bool isStart : {true, false}) {
            const QString id = boundTo(arrow, isStart);
            const qsizetype index = indexOf(scene, id);
            if (index < 0 || moved.count(id) || points.size() < 2) continue;
            const Element shape = scene.elements[index];
            const bool isBound = isOn(shape, isStart ? points.first() : points.last(), reach);
            attach(scene, arrow, isStart, isBound ? std::optional(shape) : std::nullopt, stamp);
        }
    }
}

// As in Excalidraw, elbow arrows between shapes that do not both move stay, with their labels.
ElementIds withoutHeldElbows(const QList<Element> &visible, ElementIds ids) {
    ElementIds held;
    for (const Element &arrow : visible) {
        const QString start = boundTo(arrow, true), end = boundTo(arrow, false);
        if (isElbowed(arrow) && !start.isEmpty() && !end.isEmpty() && !(ids.count(start) && ids.count(end)))
            held.insert(arrow.id());
    }
    for (const Element &element : visible)
        if (held.count(element.id()) || held.count(element.containerId())) ids.erase(element.id());
    return ids;
}

void apply(SceneState &state, const MoveSelection &move, Stamp &stamp) {
    if (move.dx == 0 && move.dy == 0) return;
    const QList<Element> visible = state.scene.visible();
    const ElementIds moved = withoutHeldElbows(visible, withFrameContents(visible, state.selection));
    transform(state.scene, moved, QTransform::fromTranslate(move.dx, move.dy), moved, stamp);
    letGoBeside(state, moved, move.reach, stamp);
}

void apply(SceneState &state, const ResizeSelection &resize, Stamp &stamp) {
    if (resize.scaleX <= 0 || resize.scaleY <= 0) return;
    const SelectionFrame frame = state.selectionFrame();
    bool isRigid = false, holdsFrame = false;
    ElementIds all;
    for (const Element &element : std::as_const(state.scene.elements)) {
        all.insert(element.id());
        if (!state.selection.count(element.id())) continue;
        const ElementType type = element.type();
        isRigid |= element.angle() != frame.angle || type == ElementType::Text || type == ElementType::Image;
        holdsFrame |= type == ElementType::Frame;
    }
    qreal x = resize.scaleX, y = resize.scaleY;
    // Whichever side the writer changed more decides.
    if (isRigid) x = y = std::abs(std::log(x)) > std::abs(std::log(y)) ? x : y;
    const QPointF anchor = cornerOf(frame.box, resize.anchor);
    const QTransform turned = turnAbout(frame.box.center(), frame.angle);
    const QTransform by =
        turned.inverted()
        * QTransform::fromTranslate(anchor.x(), anchor.y()).scale(x, y).translate(-anchor.x(), -anchor.y()) * turned;
    if (by.isIdentity()) return;
    transform(state.scene, state.selection, by, holdsFrame ? all : state.selection, stamp, stretch);
    letGoBeside(state, state.selection, resize.reach, stamp);
}

void apply(SceneState &state, const StartCrop &start, Stamp &) {
    const std::optional<Element> image = state.image();
    if (image && !image->box().isEmpty() && !shownPart(*image, start.original).isEmpty())
        state.cropping = Cropping{start.original};
}

void apply(SceneState &state, const CropImage &crop, Stamp &stamp) {
    if (!state.cropping) return;
    const Element before = state.image().value_or(Element{});
    const auto [box, json] = cropped(before, state.cropping->original, crop.edges, crop.by);
    const QRectF old = before.box();
    const QTransform turned = before.rotation();
    const QTransform by = turned.inverted()
                          * QTransform::fromTranslate(box.x(), box.y())
                                .scale(box.width() / old.width(), box.height() / old.height())
                                .translate(-old.x(), -old.y())
                          * turned;
    Element &image = state.scene.elements[indexOf(state.scene, before.id())];
    image.json["crop"] = json;
    if (by.isIdentity() && image != before) stamp.touch(image);
    transform(state.scene, state.selection, by, state.selection, stamp, stretch);
}

bool isOnArrow(const Scene &scene, const Element &label) {
    const qsizetype index = indexOf(scene, label.containerId());
    return index >= 0 && scene.elements[index].type() == ElementType::Arrow;
}

// As in Excalidraw, a label stays centred on its arrow.
QStringList styleKeysOf(const Scene &scene, const Element &element) {
    QStringList keys = element.styleKeys();
    if (!element.containerId().isEmpty() && isOnArrow(scene, element)) keys.removeOne("textAlign");
    return keys;
}

// Arrows let go of the shapes that stay.
void letGo(Scene &scene, const ElementIds &ids, Stamp &stamp) {
    for (Element &arrow : scene.elements) {
        if (!ids.count(arrow.id()) || isElbowed(arrow)) continue;
        for (const char *end : {"startBinding", "endBinding"}) {
            const QString shape = std::as_const(arrow).json[end]["elementId"].toString();
            if (shape.isEmpty() || ids.count(shape)) continue;
            arrow.json[end] = QJsonValue::Null;
            unbind(scene, shape, arrow.id(), stamp);
        }
    }
}

void apply(SceneState &state, const RotateSelection &rotate, Stamp &stamp) {
    const std::optional<Pivot> pivot = state.pivot();
    if (!pivot || rotate.angle == 0) return;
    letGo(state.scene, state.selection, stamp);
    transform(state.scene, state.selection, turnAbout(pivot->centre, rotate.angle), state.selection, stamp,
              [&](Element &element, const QTransform &by) { turn(element, by, rotate.angle); });
    // Labels stay level on their arrows.
    for (Element &label : state.scene.elements)
        if (state.selection.count(label.id()) && isOnArrow(state.scene, label)) label.json["angle"] = 0;
}

// Gives a text the box its words fill, and its container the size to hold them.
void layOut(Scene &scene, Element &text, Stamp &stamp) {
    const qsizetype index = indexOf(scene, text.containerId());
    const std::optional<Element> container = index < 0 ? std::nullopt : std::optional(scene.elements[index]);
    const TextLayout laid = layOut(text, container);
    text.json["text"] = laid.text;
    text.json["x"] = laid.box.x();
    text.json["y"] = laid.box.y();
    text.json["width"] = laid.box.width();
    text.json["height"] = laid.box.height();
    if (!container || laid.container == container->box().size()) return;
    const QRectF box = container->box();
    transform(scene, {container->id()},
              QTransform::fromTranslate(box.x(), box.y())
                  .scale(laid.container.width() / box.width(), laid.container.height() / box.height())
                  .translate(-box.x(), -box.y()),
              {container->id()}, stamp);
}

void settleLabels(Scene &scene, const Element &before, const Element &line, Stamp &stamp) {
    carryLabels(scene, {{line.id(), {before, line}}}, stamp);
    for (Element &label : scene.elements)
        if (label.containerId() == line.id() && !label.isDeleted()) {
            layOut(scene, label, stamp);
            stamp.touch(label);
        }
}

// What is tied to a line follows its new points.
void retie(Scene &scene, const Element &before, Element &line, Stamp &stamp) {
    if (isElbowed(line)) reroute(scene, line);
    for (const bool isStart : {true, false}) {
        if (line.type() != ElementType::Arrow || isElbowed(line)) break;
        const qsizetype shape = indexOf(scene, boundTo(line, isStart));
        // Its arrow may now come from another side.
        if (shape >= 0 && line.json.value(bindingKey(isStart))["focus"].isDouble())
            attach(scene, line, isStart, scene.elements[shape], stamp);
    }
    stamp.touch(line);
    settleLabels(scene, before, line, stamp);
    reframe(scene, {line.id()}, stamp);
}

void apply(SceneState &state, const MovePoint &move, Stamp &stamp) {
    const std::optional<Element> before = state.line();
    if (!before) return;
    Scene &scene = state.scene;
    QPolygonF points = shownPoints(*before);
    const bool isElbow = isElbowed(*before), isInner = move.index > 0 && move.index < points.size() - 1;
    if (isElbow && (isInner || move.isNew)) return;
    if (move.isNew) points.insert(move.index, move.to);
    QPointF &point = points[move.index], &first = points.first(), &last = points.last();
    const bool isStart = move.index == 0, isEnd = move.index == points.size() - 1;
    point = move.to;
    if ((isStart || isEnd) && before->json["polygon"].toBool()) first = last = move.to;
    // Excalidraw closes a line whose ends come close.
    else if ((isStart || isEnd) && !isElbow && points.size() > 2 && QLineF(first, last).length() <= move.reach)
        point = isStart ? last : first;
    Element &line = scene.elements[indexOf(scene, before->id())];
    showPoints(line, points);
    if (line.type() == ElementType::Arrow && (isStart || isEnd)) land(scene, line, isStart, move.reach, stamp);
    retie(scene, *before, line, stamp);
    // As in Excalidraw's line editor, the held point is chosen.
    if (state.point) state.point = move.index;
}

void apply(SceneState &state, const MovePart &move, Stamp &stamp) {
    const std::optional<Element> before = state.line();
    if (!before || !isElbowed(*before)) return;
    PartedWay way{shownPoints(*before), before->fixedParts()};
    if (move.index < 1 || move.index >= way.points.size()) return;
    const auto endAt = [&](QPointF at, bool isStart) {
        const qsizetype shape = indexOf(state.scene, boundTo(*before, isStart));
        return ElbowEnd{at, shape < 0 ? std::nullopt : std::optional(state.scene.elements[shape])};
    };
    way = withPartAt(way, move.index, move.to, endAt(way.points.first(), true), endAt(way.points.last(), false));
    Element &line = state.scene.elements[indexOf(state.scene, before->id())];
    showPoints(line, way.points);
    QJsonArray fixed;
    for (const qsizetype index : way.fixed)
        fixed.append(QJsonObject{{"index", index}});
    line.json["fixedSegments"] = fixed;
    line.json["startIsSpecial"] = line.json["endIsSpecial"] = false;
    retie(state.scene, *before, line, stamp);
}

void apply(SceneState &state, const SelectPoint &select, Stamp &) { state.point = select.index; }

void apply(SceneState &state, const RemovePoint &, Stamp &stamp) {
    if (!state.point) return;
    const Element before = state.line().value_or(Element{});
    const qsizetype index = *state.point;
    QPolygonF points = shownPoints(before);
    const bool isStart = index == 0, isEnd = index == points.size() - 1;
    points.remove(index);
    Element &line = state.scene.elements[indexOf(state.scene, before.id())];
    if (before.json["polygon"].toBool()) {
        // As in Excalidraw, it closes at the next corner.
        if (isStart) points.last() = points.first();
        if (isEnd) points.first() = points.last();
        line.json["polygon"] = points.size() > 3;
    }
    showPoints(line, points);
    if (line.type() == ElementType::Arrow && (isStart || isEnd))
        attach(state.scene, line, isStart, std::nullopt, stamp);
    retie(state.scene, before, line, stamp);
    state.point = std::max<qsizetype>(index - 1, 0);
}

void write(Scene &scene, Element &text, const QString &words, Stamp &stamp) {
    text.json["originalText"] = words;
    text.json["rawText"] = words;
    layOut(scene, text, stamp);
}

void apply(SceneState &state, const AddText &added, Stamp &stamp) {
    if (added.text.trimmed().isEmpty()) return;
    Scene &scene = state.scene;
    // Measured below; a box without a size has no place.
    const QPointF corner = added.position - QPointF(anchorOf(added.style.textAlign), 0);
    Element text{created("text", {corner, QSizeF(1, 1)}, added.style, scene, stamp)};
    const QJsonObject own{{"fontSize", added.style.fontSize},
                          {"fontFamily", added.style.fontFamily},
                          {"lineHeight", lineHeightOf(added.style.fontFamily)},
                          {"textAlign", added.style.textAlign},
                          {"verticalAlign", "top"},
                          {"containerId", QJsonValue::Null},
                          {"autoResize", true},
                          {"baseFontSize", QJsonValue::Null},
                          {"labelPosition", QJsonValue::Null},
                          {"hasTextLink", false}};
    for (auto each = own.begin(); each != own.end(); ++each)
        text.json[each.key()] = each.value();
    const bool isLabelled = std::any_of(scene.elements.begin(), scene.elements.end(), [&](const Element &each) {
        return !each.isDeleted() && each.containerId() == added.containerId;
    });
    const qsizetype index = isLabelled ? -1 : indexOf(scene, added.containerId);
    if (index >= 0) {
        Element &container = scene.elements[index];
        text.json["containerId"] = container.id();
        text.json["textAlign"] = "center";
        text.json["verticalAlign"] = "middle";
        text.json["groupIds"] = container.json["groupIds"];
        if (container.type() != ElementType::Arrow) text.json["angle"] = container.json["angle"];
        QJsonArray bound = container.json["boundElements"].toArray();
        bound.append(QJsonObject{{"id", text.id()}, {"type", "text"}});
        container.json["boundElements"] = bound;
        stamp.touch(container);
    }
    write(scene, text, added.text, stamp);
    // Excalidraw keeps a label right above its shape.
    scene.elements.insert(index < 0 ? scene.elements.size() : index + 1, text);
    reframe(scene, {text.id()}, stamp);
}

void rename(Element &frame, const QString &words, Stamp &stamp) {
    // Excalidraw keeps names on one line.
    const QString name = words.simplified();
    if (frame.json.value("name").toString() == name) return;
    frame.json["name"] = name.isEmpty() ? QJsonValue() : name;
    stamp.touch(frame);
}

void apply(SceneState &state, const SetText &set, Stamp &stamp) {
    Scene &scene = state.scene;
    const qsizetype index = indexOf(scene, set.id);
    if (index < 0) return;
    if (scene.elements[index].type() == ElementType::Frame) return rename(scene.elements[index], set.text, stamp);
    if (scene.elements[index].typedText() == set.text) return;
    if (set.text.trimmed().isEmpty()) return remove(scene, {set.id}, stamp);
    Element text = scene.elements[index];
    write(scene, text, set.text, stamp);
    stamp.touch(text);
    scene.elements[index] = text;
}

void apply(SceneState &state, const SetStyle &set, Stamp &stamp) {
    for (Element &element : state.scene.elements) {
        if (!state.selection.count(element.id())) continue;
        const Element before = element;
        for (const QString &key : styleKeysOf(state.scene, element))
            if (set.style.contains(key)) restyle(element, key, set.style[key]);
        const auto isNew = [&](const char *key) { return element.json.value(key) != before.json.value(key); };
        if (isElbowed(element) != isElbowed(before)) {
            rebend(state.scene, element, stamp);
            settleLabels(state.scene, before, element, stamp);
        }
        // As in Excalidraw, another sloppiness is drawn anew.
        if (isNew("roughness")) element.json["seed"] = stamp.number();
        if (isNew("fontFamily")) element.json["lineHeight"] = lineHeightOf(element.fontFamily());
        if (isNew("fontSize") || isNew("fontFamily") || isNew("textAlign")) layOut(state.scene, element, stamp);
        if (element != before) stamp.touch(element);
    }
}

void apply(SceneState &state, const DeleteSelection &, Stamp &stamp) {
    const QList<Element> visible = state.scene.visible();
    const ElementIds chosen = state.selection;
    const bool isOnlyFrames = std::all_of(visible.begin(), visible.end(), [&](const Element &element) {
        return element.type() == ElementType::Frame || !chosen.count(element.id());
    });
    state.selection = withFrameContents(visible, chosen);
    remove(state.scene, isOnlyFrames ? chosen : state.selection, stamp);
    for (Element &element : state.scene.elements) {
        if (element.isDeleted() || !chosen.count(element.frameId())) continue;
        element.json["frameId"] = QJsonValue::Null;
        stamp.touch(element);
    }
}

// How far right and down of what they copy Excalidraw puts copies.
constexpr qreal copyShift = 10;

// New names for copies of these and for their groups.
QHash<QString, QString> namesFor(const QList<Element> &copied, const Scene &scene, Stamp &stamp) {
    QHash<QString, QString> renamed;
    const auto rename = [&](const QString &id) {
        if (!renamed.contains(id)) renamed.insert(id, stamp.id(scene));
    };
    for (const Element &element : copied) {
        rename(element.id());
        for (const QJsonValue &group : element.json["groupIds"].toArray())
            rename(group.toString());
    }
    return renamed;
}

// Moved, under new ids and without ties to what is not copied.
Element copyOf(Element element, const QHash<QString, QString> &renamed, QPointF by, Stamp &stamp) {
    place(element, QTransform::fromTranslate(by.x(), by.y()));
    QJsonObject &json = element.json;
    const auto follow = [&](const QJsonValue &id) {
        const QString name = renamed.value(id.toString());
        return name.isEmpty() ? QJsonValue() : name;
    };
    QJsonArray groups, bound;
    for (const QJsonValue &group : json.value("groupIds").toArray())
        groups.append(follow(group));
    for (const QJsonValue &each : json.value("boundElements").toArray()) {
        QJsonObject binding = each.toObject();
        binding["id"] = follow(binding["id"]);
        if (!binding["id"].isNull()) bound.append(binding);
    }
    for (const char *end : {"startBinding", "endBinding"}) {
        QJsonObject binding = json.value(end).toObject();
        if (binding.isEmpty()) continue;
        binding["elementId"] = follow(binding["elementId"]);
        json[end] = binding["elementId"].isNull() ? QJsonValue() : binding;
    }
    if (json.contains("containerId")) json["containerId"] = follow(json["containerId"]);
    if (renamed.contains(element.frameId())) json["frameId"] = follow(json["frameId"]);
    json["id"] = follow(json["id"]);
    json["groupIds"] = groups;
    if (json.value("boundElements").isArray()) json["boundElements"] = bound;
    // Excalidraw numbers it by its place in the file.
    json["index"] = QJsonValue::Null;
    json["seed"] = stamp.number();
    json["created"] = stamp.epochMs;
    stamp.touch(element);
    return element;
}

void apply(SceneState &state, const DuplicateSelection &, Stamp &stamp) {
    Scene &scene = state.scene;
    const QList<Element> visible = scene.visible();
    const QHash<QString, Element> known = byId(visible);
    const ElementIds chosen = withFrameContents(visible, state.selection);
    const QHash<QString, QString> renamed = namesFor(state.copied(), scene, stamp);
    ElementIds copied, selection;
    for (const QString &id : chosen)
        copied.insert(renamed[id]);
    for (const QString &id : state.selection)
        selection.insert(renamed[id]);
    // The copies of a whole group, frame or labelled shape lie together right above it.
    QHash<QString, QList<Element>> copies, copiesOver;
    QHash<QString, QString> tops;
    for (const Element &element : std::as_const(scene.elements)) {
        if (!chosen.count(element.id())) continue;
        const Element shape = known.value(element.containerId(), element);
        const QString unit = unitOf(known.value(chosen.count(shape.frameId()) ? shape.frameId() : shape.id()), known);
        copies[unit].append(copyOf(element, renamed, {copyShift, copyShift}, stamp));
        tops[unit] = element.id();
    }
    for (auto top = tops.cbegin(); top != tops.cend(); ++top)
        copiesOver.insert(top.value(), copies[top.key()]);
    QList<Element> stack;
    for (const Element &element : std::as_const(scene.elements))
        stack << element << copiesOver.value(element.id());
    scene.elements = stack;
    reframe(scene, copied, stamp);
    state.selection = selection;
}

void apply(SceneState &state, const Paste &paste, Stamp &stamp) {
    if (paste.elements.isEmpty()) return;
    const QHash<QString, QString> renamed = namesFor(paste.elements, state.scene, stamp);
    const QHash<QString, Element> known = byId(paste.elements);
    QPointF by = paste.middle - Scene{paste.elements, {}}.bounds().center();
    const QList<Element> visible = state.scene.visible();
    const auto isCovering = [&] {
        Element copy = paste.elements.first();
        place(copy, QTransform::fromTranslate(by.x(), by.y()));
        return std::any_of(visible.begin(), visible.end(),
                           [&](const Element &each) { return each.type() == copy.type() && each.box() == copy.box(); });
    };
    // By whole cells, so that it stays on the grid.
    const std::optional<Grid> grid = state.scene.grid();
    const qreal step = grid ? std::ceil(copyShift / grid->size) * grid->size : copyShift;
    while (isCovering())
        by += {step, step};
    ElementIds copied;
    state.selection.clear();
    for (const Element &element : paste.elements) {
        Element copy = copyOf(element, renamed, by, stamp);
        copied.insert(copy.id());
        // A label is as framed as its shape.
        if (!known.contains(known.value(element.containerId(), element).frameId())) {
            state.selection.insert(copy.id());
            copy.json["frameId"] = QJsonValue::Null;
        }
        state.scene.elements.append(copy);
    }
    reframe(state.scene, copied, stamp);
}

struct Stacked {
    Element element;
    // The frame it is in or is itself, or empty.
    QString frame;
    QString unit;
    bool isMoved;
    // The frame it cannot leave, or empty.
    QString within;
};

// The end of the topmost that fits.
template <class Fits> QList<Stacked>::iterator above(QList<Stacked> &stack, const Fits &fits) {
    return std::find_if(stack.rbegin(), stack.rend(), fits).base();
}

void raiseByOne(QList<Stacked> &stack) {
    for (qsizetype i = stack.size() - 1; i >= 0; --i) {
        const Stacked moved = stack[i];
        if (!moved.isMoved) continue;
        const auto next = std::find_if(stack.begin() + i + 1, stack.end(), [&](const Stacked &each) {
            return !each.element.isDeleted() && (moved.within.isEmpty() || each.element.frameId() == moved.within);
        });
        if (next == stack.end() || next->isMoved) continue;
        const Stacked passed = *next;
        const bool isFramed = moved.within.isEmpty() && !passed.frame.isEmpty();
        std::rotate(stack.begin() + i, stack.begin() + i + 1, above(stack, [&](const Stacked &each) {
                        return isFramed ? each.frame == passed.frame : each.unit == passed.unit;
                    }));
    }
}

void raiseToTop(QList<Stacked> &stack) {
    std::set<QString> frames;
    for (const Stacked &each : std::as_const(stack))
        if (each.isMoved) frames.insert(each.within);
    for (const QString &frame : frames) {
        const auto top = above(stack, [&](const Stacked &each) { return frame.isEmpty() || each.frame == frame; });
        std::stable_partition(stack.begin(), top,
                              [&](const Stacked &each) { return !each.isMoved || each.within != frame; });
    }
}

void apply(SceneState &state, const OrderSelection &order, Stamp &stamp) {
    QList<Element> &elements = state.scene.elements;
    const QList<Element> visible = state.scene.visible();
    const QHash<QString, Element> known = byId(visible);
    const ElementIds moved = withFrameContents(visible, state.selection);
    QList<Stacked> stack;
    for (const Element &element : std::as_const(elements)) {
        const bool isFrame = element.type() == ElementType::Frame;
        const QString frame = isFrame ? element.id() : known.value(element.containerId(), element).frameId();
        stack.append({element, frame, unitOf(element, known), moved.count(element.id()) > 0,
                      isFrame || moved.count(frame) ? QString() : frame});
    }
    const bool isUp = order.to == Order::Forward || order.to == Order::ToFront;
    if (!isUp) std::reverse(stack.begin(), stack.end());
    order.to == Order::Forward || order.to == Order::Backward ? raiseByOne(stack) : raiseToTop(stack);
    if (!isUp) std::reverse(stack.begin(), stack.end());
    QList<Element> ordered;
    for (const Stacked &each : std::as_const(stack))
        ordered.append(each.element);
    if (ordered == elements) return;
    elements = ordered;
    for (Element &element : elements) {
        if (!moved.count(element.id())) continue;
        element.json["index"] = QJsonValue::Null;
        stamp.touch(element);
    }
}

void apply(SceneState &state, const GroupSelection &, Stamp &stamp) {
    if (!state.canGroup()) return;
    QList<Element> &elements = state.scene.elements;
    const auto isMember = [&](const Element &element) { return state.selection.count(element.id()) > 0; };
    std::set<QString> frames;
    for (const Element &element : std::as_const(elements))
        if (isMember(element) && !state.selection.count(element.containerId())) frames.insert(element.frameId());
    const QString group = stamp.id(state.scene);
    for (Element &element : elements) {
        if (!isMember(element)) continue;
        QJsonArray groups = element.json["groupIds"].toArray();
        groups.append(group);
        element.json["groupIds"] = groups;
        // As in Excalidraw, members from different frames leave them.
        if (frames.size() > 1) element.json["frameId"] = QJsonValue::Null;
        element.json["index"] = QJsonValue::Null;
        stamp.touch(element);
    }
    const auto top = std::find_if(elements.rbegin(), elements.rend(), isMember).base();
    std::stable_partition(elements.begin(), top, std::not_fn(isMember));
}

void apply(SceneState &state, const UngroupSelection &, Stamp &stamp) {
    if (!state.canUngroup()) return;
    for (Element &element : state.scene.elements) {
        if (!state.selection.count(element.id()) || element.groupId().isEmpty()) continue;
        QJsonArray groups = element.json["groupIds"].toArray();
        groups.removeLast();
        element.json["groupIds"] = groups;
        stamp.touch(element);
    }
    // Each of them may now lie outside its frame.
    reframe(state.scene, state.selection, stamp);
}

void setLocked(Scene &scene, const ElementIds &ids, bool isLocked, Stamp &stamp) {
    for (Element &element : scene.elements) {
        if (!ids.count(element.id()) || element.isLocked() == isLocked) continue;
        element.json["locked"] = isLocked;
        stamp.touch(element);
    }
}

void apply(SceneState &state, const LockSelection &, Stamp &stamp) {
    setLocked(state.scene, withFrameContents(state.scene.visible(), state.selection), true, stamp);
    state.selection.clear();
}

// Elements of unknown types stay locked, as the writer does not see them.
ElementIds lockedIn(const Scene &scene) {
    ElementIds locked;
    for (const Element &element : scene.elements)
        if (element.isLocked() && !element.isDeleted() && element.type() != ElementType::Unknown)
            locked.insert(element.id());
    return locked;
}

void apply(SceneState &state, const UnlockAll &, Stamp &stamp) {
    const ElementIds locked = lockedIn(state.scene);
    if (locked.empty()) return;
    setLocked(state.scene, locked, false, stamp);
    state.selection = withCompanions(state.scene.visible(), locked);
}

void apply(SceneState &state, const Unlock &unlock, Stamp &stamp) {
    const QList<Element> visible = state.scene.visible();
    state.selection = withCompanions(visible, {unlock.id});
    setLocked(state.scene, withFrameContents(visible, state.selection), false, stamp);
}

QRectF boundsOf(const QList<Element> &visible, const ElementIds &ids) {
    QPolygonF corners;
    for (const Element &element : visible) {
        if (!ids.count(element.id())) continue;
        const QRectF bounds = element.bounds();
        corners << bounds.topLeft() << bounds.bottomRight();
    }
    return corners.boundingRect();
}

// The selected groups and shapes, but not the arrows between them.
QList<ElementIds> alignableIn(const SceneState &state) {
    const QList<Element> visible = state.scene.visible();
    const QHash<QString, Element> known = byId(visible);
    const auto isBound = [&](const Element &arrow, const char *end) {
        return state.selection.count(arrow.json[end]["elementId"].toString()) > 0;
    };
    // In the order of the scene, which decides between equal places.
    QStringList keys;
    QHash<QString, ElementIds> units;
    ElementIds following;
    for (const Element &element : visible) {
        if (!state.selection.count(element.id())) continue;
        if (element.type() == ElementType::Frame) return {};
        const QString key = unitOf(element, known);
        if (!units.contains(key)) keys.append(key);
        units[key].insert(element.id());
        if (isBound(element, "startBinding") || isBound(element, "endBinding")) following.insert(element.id());
    }
    QList<ElementIds> alignable;
    // An arrow in a group has the group's key.
    for (const QString &key : std::as_const(keys))
        if (!following.count(key)) alignable.append(units[key]);
    return alignable;
}

// The first edge, the centre or the last edge.
qreal placeOf(const QRectF &box, Qt::Orientation along, qreal at) {
    return along == Qt::Horizontal ? box.left() + at * box.width() : box.top() + at * box.height();
}

void shift(Scene &scene, const ElementIds &ids, Qt::Orientation along, qreal by, Stamp &stamp) {
    if (std::abs(by) < 1e-9) return;
    const bool isAcross = along == Qt::Horizontal;
    transform(scene, ids, QTransform::fromTranslate(isAcross ? by : 0, isAcross ? 0 : by), ids, stamp);
}

void apply(SceneState &state, const AlignSelection &align, Stamp &stamp) {
    const QList<Element> visible = state.scene.visible();
    const QList<ElementIds> units = alignableIn(state);
    ElementIds all;
    for (const ElementIds &unit : units)
        all.insert(unit.begin(), unit.end());
    const qreal line = placeOf(boundsOf(visible, all), align.along, align.at);
    for (const ElementIds &unit : units)
        shift(state.scene, unit, align.along, line - placeOf(boundsOf(visible, unit), align.along, align.at), stamp);
}

void apply(SceneState &state, const DistributeSelection &distribute, Stamp &stamp) {
    struct Unit {
        ElementIds ids;
        qreal first, last;
        qreal centre() const { return (first + last) / 2; }
    };
    const QList<Element> visible = state.scene.visible();
    QList<Unit> units;
    qreal filled = 0;
    for (const ElementIds &ids : alignableIn(state)) {
        const QRectF box = boundsOf(visible, ids);
        units.append({ids, placeOf(box, distribute.along, 0), placeOf(box, distribute.along, 1)});
        filled += units.last().last - units.last().first;
    }
    if (units.size() < 3) return;
    std::stable_sort(units.begin(), units.end(), [](const Unit &a, const Unit &b) { return a.centre() < b.centre(); });
    const auto first =
        std::min_element(units.begin(), units.end(), [](const Unit &a, const Unit &b) { return a.first < b.first; });
    const auto last =
        std::max_element(units.begin(), units.end(), [](const Unit &a, const Unit &b) { return a.last < b.last; });
    const qreal gap = (last->last - first->first - filled) / qreal(units.size() - 1);
    const qreal step = (last->centre() - first->centre()) / qreal(units.size() - 1);
    qreal next = gap < 0 ? first->centre() : first->first;
    for (auto unit = units.begin(); unit != units.end(); ++unit) {
        if (gap >= 0) {
            shift(state.scene, unit->ids, distribute.along, next - unit->first, stamp);
            next += unit->last - unit->first + gap;
        } else if (unit != first && unit != last) {
            next += step;
            shift(state.scene, unit->ids, distribute.along, next - unit->centre(), stamp);
        }
    }
}

void apply(SceneState &state, const FlipSelection &flip, Stamp &stamp) {
    Scene &scene = state.scene;
    const QHash<QString, Element> before = byId(scene.visible());
    bool isTied = true;
    // A label is as tied as its arrow.
    for (const Element &element : before)
        if (state.selection.count(element.id()) && !state.selection.count(element.containerId()))
            isTied &= element.type() == ElementType::Arrow
                      && (element.json["startBinding"].isObject() || element.json["endBinding"].isObject());
    if (isTied) {
        for (Element &arrow : scene.elements) {
            if (!state.selection.count(arrow.id()) || arrow.startArrowhead() == arrow.endArrowhead()) continue;
            const QJsonValue start = arrow.json["startArrowhead"];
            arrow.json["startArrowhead"] = arrow.json["endArrowhead"];
            arrow.json["endArrowhead"] = start;
            stamp.touch(arrow);
        }
        return;
    }
    const ElementIds flipped = withFrameContents(scene.visible(), state.selection);
    const QPointF centre = state.selectionBounds().center();
    const bool isAcross = flip.along == Qt::Horizontal;
    letGo(scene, flipped, stamp);
    const QTransform by = QTransform::fromTranslate(centre.x(), centre.y())
                              .scale(isAcross ? -1 : 1, isAcross ? 1 : -1)
                              .translate(-centre.x(), -centre.y());
    transform(scene, flipped, by, flipped, stamp);
    // A label keeps to the side of its shape that it is aligned to.
    for (Element &label : scene.elements) {
        const Element shape = before.value(label.containerId());
        if (!flipped.count(label.id()) || shape.id().isEmpty() || shape.type() == ElementType::Arrow) continue;
        const QPointF shift = sameSpot(shape, by).map(before[label.id()].box().center()) - label.box().center();
        place(label, QTransform::fromTranslate(shift.x(), shift.y()));
    }
}

void paintCanvas(Scene &scene, const QString &color) {
    if (color == scene.canvasColor()) return;
    QJsonObject appState = scene.rest["appState"].toObject();
    appState["viewBackgroundColor"] = color;
    scene.rest["appState"] = appState;
}

void apply(SceneState &state, const SetCanvasColor &set, Stamp &) { paintCanvas(state.scene, set.color); }

void apply(SceneState &state, const SetGrid &set, Stamp &) {
    if (set.isOn == state.scene.grid().has_value()) return;
    const Grid grid = state.scene.storedGrid();
    QJsonObject appState = state.scene.rest["appState"].toObject();
    appState["gridModeEnabled"] = set.isOn;
    appState["gridSize"] = grid.size;
    appState["gridStep"] = grid.step;
    // Obsidian's plugin would turn the grid on for this older key.
    appState.remove("previousGridSize");
    state.scene.rest["appState"] = appState;
}

// The element without what every edit changes.
QJsonObject content(const Element &element) {
    QJsonObject json = element.json;
    for (const char *key : {"version", "versionNonce", "updated"})
        json.remove(key);
    return json;
}

// What each of these lies right above, leaving out all others.
QHash<QString, QString> underEach(const QList<Element> &elements, const QHash<QString, Element> &these) {
    QHash<QString, QString> under;
    QString last;
    for (const Element &element : elements)
        if (these.contains(element.id())) under.insert(element.id(), std::exchange(last, element.id()));
    return under;
}

// Takes the last of from, under newer versions, as a merge ignores older ones.
void travel(SceneState &state, QList<Scene> &from, QList<Scene> &to, Stamp &stamp) {
    if (from.isEmpty()) return;
    to.append(state.scene);
    const Scene last = from.takeLast();
    paintCanvas(state.scene, last.canvasColor());
    const QList<Element> &wanted = last.elements;
    const QHash<QString, Element> kept = byId(wanted), known = byId(state.scene.elements);
    const QHash<QString, QString> under = underEach(state.scene.elements, kept), underWanted = underEach(wanted, kept);
    auto next = wanted.begin();
    for (Element &element : state.scene.elements) {
        if (!kept.contains(element.id())) {
            if (!element.isDeleted()) remove(element, stamp);
            continue;
        }
        const Element then = *next++;
        element = known[then.id()];
        const bool isPlaced = under[then.id()] == underWanted[then.id()];
        if (isPlaced && (then == element || content(then) == content(element))) continue;
        const QJsonValue version = element.json["version"];
        element = then;
        element.json["version"] = version;
        stamp.touch(element);
    }
    // What is selected may be locked or grouped again.
    const QList<Element> visible = state.scene.visible();
    ElementIds selection;
    for (const Element &element : visible)
        if (state.selection.count(element.id()) && element.isEditable()) selection.insert(element.id());
    state.selection = withCompanions(visible, selection);
}

void apply(SceneState &state, const Undo &, Stamp &stamp) { travel(state, state.undo, state.redo, stamp); }

void apply(SceneState &state, const Redo &, Stamp &stamp) { travel(state, state.redo, state.undo, stamp); }

// A note lists its files under names of these characters.
bool isFileId(const QString &id) {
    return !id.isEmpty() && std::all_of(id.begin(), id.end(), [](QChar each) {
        return each == '_' || (each.unicode() < 128 && each.isLetterOrNumber());
    });
}

void apply(SceneState &state, const AddImage &added, Stamp &stamp) {
    if (!isFileId(added.fileId) || added.size.isEmpty()) return;
    const qreal longest = std::max(added.size.width(), added.size.height());
    QRectF box({}, added.size * std::min(1., longestImage / longest));
    box.moveCenter(added.center);
    Style style{"transparent"};
    style.opacity = added.opacity;
    QJsonObject json = created("image", box, style, state.scene, stamp);
    json["fileId"] = added.fileId;
    // The vault has the file already.
    json["status"] = "saved";
    json["scale"] = QJsonArray{1, 1};
    json["crop"] = QJsonValue::Null;
    add(state.scene, json, stamp);
    state.selection = {json["id"].toString()};
}

// What is selected without the labels of selected shapes, which go with them.
QList<Element> unlabelled(const SceneState &state) {
    QList<Element> chosen;
    for (const Element &element : state.scene.visible())
        if (state.selection.count(element.id()) && !state.selection.count(element.containerId()))
            chosen.append(element);
    return chosen;
}

void apply(SceneState &state, const SetLink &set, Stamp &stamp) {
    const std::optional<Element> linked = state.linkable();
    const QString link = QString(set.link).remove('\n').trimmed();
    if (!linked || linked->link() == link) return;
    for (Element &element : state.scene.elements) {
        if (element.id() != linked->id()) continue;
        element.json["link"] = link.isEmpty() ? QJsonValue() : QJsonValue(link);
        stamp.touch(element);
    }
}

// Any edit can delete what is selected.
void deselectDeleted(SceneState &state) {
    for (const Element &element : std::as_const(state.scene.elements))
        if (element.isDeleted()) state.selection.erase(element.id());
}

// Another selection or too few points leave none chosen.
void deselectPoint(SceneState &state, const ElementIds &before) {
    if (!state.point) return;
    const std::optional<Element> line = state.selection == before ? state.line() : std::nullopt;
    const qsizetype count = line && !isElbowed(*line) ? line->points().size() : 0;
    if (count <= 2 || *state.point >= count) state.point.reset();
}

} // namespace

QRectF SceneState::selectionBounds() const {
    // Without names, which keep their size when frames are resized.
    return boundsOf(scene.visible(), selection);
}

SelectionFrame SceneState::selectionFrame() const {
    const QList<Element> chosen = unlabelled(*this);
    if (chosen.size() != 1 || chosen.first().angle() == 0) return {selectionBounds()};
    return {chosen.first().box(), chosen.first().angle()};
}

QJsonObject SceneState::selectionStyle() const {
    QJsonObject style;
    for (const Element &element : scene.elements) {
        if (!selection.count(element.id())) continue;
        for (const QString &key : styleKeysOf(scene, element)) {
            const bool differs = style.contains(key) && style[key] != element.style(key);
            style[key] = differs ? QJsonValue::Null : element.style(key);
        }
    }
    return style;
}

std::optional<Pivot> SceneState::pivot() const {
    const QList<Element> turned = unlabelled(*this);
    const bool holdsFrame = std::any_of(turned.begin(), turned.end(),
                                        [](const Element &element) { return element.type() == ElementType::Frame; });
    if (turned.isEmpty() || holdsFrame) return std::nullopt;
    if (turned.size() > 1) return Pivot{selectionBounds().center()};
    if (isElbowed(turned.first())) return std::nullopt;
    return Pivot{turned.first().box().center(), turned.first().angle()};
}

std::optional<Element> SceneState::line() const {
    const QList<Element> chosen = unlabelled(*this);
    if (chosen.size() != 1 || chosen.first().points().size() < 2) return std::nullopt;
    const ElementType type = chosen.first().type();
    return type == ElementType::Line || type == ElementType::Arrow ? std::optional(chosen.first()) : std::nullopt;
}

std::optional<Element> SceneState::linkable() const {
    const QList<Element> chosen = unlabelled(*this);
    return chosen.size() == 1 ? std::optional(chosen.first()) : std::nullopt;
}

std::optional<Element> SceneState::image() const {
    const QList<Element> chosen = unlabelled(*this);
    const bool isImage = chosen.size() == 1 && chosen.first().type() == ElementType::Image;
    return isImage ? std::optional(chosen.first()) : std::nullopt;
}

QList<Element> SceneState::copied() const {
    QList<Element> visible = scene.visible();
    const ElementIds chosen = withFrameContents(visible, selection);
    visible.removeIf([&](const Element &element) { return !chosen.count(element.id()); });
    return visible;
}

bool SceneState::canGroup() const {
    const QList<Element> visible = scene.visible();
    const QHash<QString, Element> known = byId(visible);
    std::set<QString> units;
    for (const Element &element : visible) {
        if (!selection.count(element.id())) continue;
        if (selection.count(element.frameId())) return false;
        units.insert(unitOf(element, known));
    }
    return units.size() > 1;
}

bool SceneState::canUngroup() const {
    return std::any_of(scene.elements.begin(), scene.elements.end(), [&](const Element &element) {
        return selection.count(element.id()) && !element.groupId().isEmpty();
    });
}

int SceneState::alignable() const { return int(alignableIn(*this).size()); }

bool SceneState::hasLocked() const { return !lockedIn(scene).empty(); }

QString SceneState::lockedAt(QPointF point, qreal radius) const { return topAt(scene.visible(), point, radius, true); }

SceneState reduce(SceneState state, const SceneAction &action) {
    const Scene before = state.scene;
    const ElementIds selected = state.selection;
    Stamp stamp{action.epochMs, QRandomGenerator(action.seed)};
    if (!std::holds_alternative<CropImage>(action.edit)) state.cropping.reset();
    const bool goesOn = state.cropping && state.cropping->isChanged;
    std::visit([&](const auto &edit) { apply(state, edit, stamp); }, snapped(state, action.edit));
    deselectDeleted(state);
    deselectPoint(state, selected);
    const bool travelled = std::holds_alternative<Undo>(action.edit) || std::holds_alternative<Redo>(action.edit);
    const bool isSame = state.scene.elements == before.elements && state.scene.canvasColor() == before.canvasColor();
    if (travelled || isSame) return state;
    state.redo.clear();
    if (goesOn) return state;
    if (state.cropping) state.cropping->isChanged = true;
    state.undo.append(before);
    if (state.undo.size() > undoLimit) state.undo.removeFirst();
    return state;
}

} // namespace excalidraw

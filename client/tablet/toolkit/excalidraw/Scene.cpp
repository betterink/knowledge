#include "Scene.h"
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QLineF>
#include <algorithm>

namespace excalidraw {

namespace {

// CSS puts the alpha of a hex colour last, Qt first.
QString alphaFirst(const QString &css) {
    if (!css.startsWith('#')) return css;
    if (css.size() == 9) return '#' + css.right(2) + css.mid(1, 6);
    if (css.size() != 5) return css;
    QString full = "#";
    // Each digit stands for two alike.
    for (const int digit : {4, 1, 2, 3})
        full += QString(2, css[digit]);
    return full;
}

QPainterPath rectangle(const QRectF &box, const QJsonValue &roundness) {
    qreal radius = roundness.isObject() ? std::min(box.width(), box.height()) / 4 : 0;
    // Type 3 also has a largest radius.
    if (roundness["type"].toInt() == 3) radius = std::min(radius, roundness["value"].toDouble(32));
    QPainterPath path;
    path.addRoundedRect(box, radius, radius);
    return path;
}

QPainterPath diamond(const QRectF &box, bool rounded) {
    const QPointF center = box.center();
    const QList<QPointF> corners{
        {center.x(), box.top()}, {box.right(), center.y()}, {center.x(), box.bottom()}, {box.left(), center.y()}};
    // How much of each side its corners take.
    const qreal cut = rounded ? 0.25 : 0;
    const auto toward = [&](QPointF corner, QPointF next) { return corner + (next - corner) * cut; };
    QPainterPath path(toward(corners[0], corners[3]));
    for (int i = 0; i < 4; ++i) {
        path.lineTo(toward(corners[i], corners[(i + 3) % 4]));
        path.cubicTo(corners[i], corners[i], toward(corners[i], corners[(i + 1) % 4]));
    }
    path.closeSubpath();
    return path;
}

// Rounded lines are Catmull-Rom curves through their points.
QPainterPath polyline(const QList<QPointF> &points, bool rounded) {
    QPainterPath path;
    if (!rounded || points.isEmpty()) {
        path.addPolygon(points);
        return path;
    }
    path.moveTo(points.first());
    for (qsizetype i = 0; i + 1 < points.size(); ++i) {
        const QPointF from = points[i], to = points[i + 1];
        const QPointF before = points[std::max<qsizetype>(i - 1, 0)],
                      after = points[std::min(i + 2, points.size() - 1)];
        path.cubicTo(from + (to - before) / 6, to - (after - from) / 6, to);
    }
    return path;
}

// Excalidraw's elbow arrows have corners of this radius, or less without room.
QPainterPath elbow(const QList<QPointF> &points) {
    constexpr qreal radius = 16;
    QPainterPath path(points.first());
    for (qsizetype i = 1; i + 1 < points.size(); ++i) {
        QLineF back(points[i], points[i - 1]), on(points[i], points[i + 1]);
        const qreal room = std::min({radius, back.length() / 2, on.length() / 2});
        back.setLength(room);
        on.setLength(room);
        path.lineTo(back.p2());
        path.quadTo(points[i], on.p2());
    }
    path.lineTo(points.last());
    return path;
}

QPainterPath unrotated(const Element &element) {
    const QJsonObject &json = element.json;
    const QRectF box =
        QRectF(json["x"].toDouble(), json["y"].toDouble(), json["width"].toDouble(), json["height"].toDouble())
            .normalized();
    const QJsonValue roundness = json["roundness"];
    const bool rounded = roundness.isObject();
    QPainterPath path;
    switch (element.type()) {
    case ElementType::Rectangle:
    case ElementType::Image: return rectangle(box, roundness);
    case ElementType::Diamond: return diamond(box, rounded);
    case ElementType::Arrow:
        if (element.isElbowed() && element.points().size() > 2) return elbow(element.points());
        [[fallthrough]];
    case ElementType::Line: return polyline(element.points(), rounded);
    case ElementType::Freedraw: return polyline(element.points(), false);
    case ElementType::Ellipse: path.addEllipse(box); break;
    case ElementType::Frame: path.addRoundedRect(box, 8, 8); break;
    case ElementType::Text:
    case ElementType::Unknown: path.addRect(box); break;
    }
    return path;
}

// Excalidraw measures shapes as if their corners were sharp.
QPainterPath sharpened(Element element) {
    if (element.type() != ElementType::Line && element.type() != ElementType::Arrow)
        element.json["roundness"] = QJsonValue::Null;
    return unrotated(element);
}

} // namespace

QColor toColor(const QString &css, const QColor &fallback) {
    const QColor color = QColor::fromString(alphaFirst(css));
    return color.isValid() ? color : fallback;
}

ElementType Element::type() const {
    static const QHash<QString, ElementType> types{
        {"rectangle", ElementType::Rectangle}, {"ellipse", ElementType::Ellipse}, {"diamond", ElementType::Diamond},
        {"line", ElementType::Line},           {"arrow", ElementType::Arrow},     {"freedraw", ElementType::Freedraw},
        {"text", ElementType::Text},           {"image", ElementType::Image},     {"frame", ElementType::Frame},
        {"magicframe", ElementType::Frame}};
    return types.value(json["type"].toString(), ElementType::Unknown);
}

QString Element::groupId() const {
    const QJsonArray groups = json["groupIds"].toArray();
    return groups.isEmpty() ? QString() : groups.last().toString();
}

QColor Element::strokeColor() const { return toColor(json["strokeColor"].toString(), Qt::black); }

QColor Element::backgroundColor() const { return toColor(json["backgroundColor"].toString(), Qt::transparent); }

bool Element::isFilled() const {
    if (type() == ElementType::Arrow || backgroundColor().alpha() == 0) return false;
    if (type() != ElementType::Line && type() != ElementType::Freedraw) return true;
    const QList<QPointF> points = this->points();
    return points.size() > 2 && QLineF(points.first(), points.last()).length() <= 8;
}

StrokeStyle Element::strokeStyle() const {
    const QString style = json["strokeStyle"].toString();
    return style == "dashed" ? StrokeStyle::Dashed : style == "dotted" ? StrokeStyle::Dotted : StrokeStyle::Solid;
}

FillStyle Element::fillStyle() const {
    const QString style = json["fillStyle"].toString();
    // Zigzags are drawn as the lines they follow.
    return style == "cross-hatch"                    ? FillStyle::CrossHatch
           : style == "hachure" || style == "zigzag" ? FillStyle::Hachure
                                                     : FillStyle::Solid;
}

QStringList styleKeysOf(ElementType type) {
    switch (type) {
    case ElementType::Unknown: return {};
    case ElementType::Image: return {"opacity", "edges"};
    case ElementType::Frame: return {"opacity"};
    case ElementType::Text: return {"opacity", "strokeColor", "fontSize", "fontFamily", "textAlign"};
    case ElementType::Arrow:
        return {"opacity",   "strokeColor", "strokeWidth",    "strokeStyle",
                "roughness", "arrowType",   "startArrowhead", "endArrowhead"};
    case ElementType::Freedraw: return {"opacity", "strokeColor", "strokeWidth", "backgroundColor", "fillStyle"};
    case ElementType::Ellipse:
        return {"opacity", "strokeColor", "strokeWidth", "strokeStyle", "backgroundColor", "fillStyle", "roughness"};
    default:
        return {"opacity",         "strokeColor", "strokeWidth", "strokeStyle",
                "backgroundColor", "fillStyle",   "roughness",   "edges"};
    }
}

QJsonValue Element::style(const QString &key) const {
    if (key == "arrowType" && isElbowed()) return "elbow";
    if (key == "edges" || key == "arrowType") return json["roundness"].isObject() ? "round" : "sharp";
    if (key == "startArrowhead" || key == "endArrowhead") return json[key].toString("none");
    if (key == "opacity") return json[key].toDouble(100);
    return json[key];
}

QList<QPointF> Element::points() const {
    const QPointF origin(json["x"].toDouble(), json["y"].toDouble());
    QList<QPointF> points;
    for (const QJsonValue &point : json["points"].toArray())
        points.append(origin + QPointF(point[0].toDouble(), point[1].toDouble()));
    return points;
}

QList<qreal> Element::pressures() const {
    QList<qreal> pressures;
    for (const QJsonValue &pressure : json["pressures"].toArray())
        pressures.append(pressure.toDouble());
    return pressures;
}

Qt::Alignment Element::textAlign() const {
    const QString align = json["textAlign"].toString();
    return align == "center" ? Qt::AlignHCenter : align == "right" ? Qt::AlignRight : Qt::AlignLeft;
}

QRectF Element::box() const { return sharpened(*this).boundingRect(); }

void Element::setBox(const QRectF &box) {
    json["x"] = box.x();
    json["y"] = box.y();
    json["width"] = box.width();
    json["height"] = box.height();
}

QTransform turnAbout(QPointF centre, qreal angle) {
    if (angle == 0) return {};
    return QTransform::fromTranslate(centre.x(), centre.y()).rotateRadians(angle).translate(-centre.x(), -centre.y());
}

QTransform Element::rotation() const {
    if (angle() == 0) return {};
    return turnAbout(box().center(), angle());
}

QPointF Element::middleBefore(qsizetype index) const {
    const QList<QPointF> points = this->points();
    const QPointF ends = points[index - 1] + points[index];
    const QPointF beyond = points[std::max<qsizetype>(index - 2, 0)] + points[std::min(index + 1, points.size() - 1)];
    const qreal bend = json["roundness"].isObject() ? 1 / 16. : 0;
    return rotation().map(ends / 2 + (ends - beyond) * bend);
}

std::set<qsizetype> Element::fixedParts() const {
    std::set<qsizetype> parts;
    for (const QJsonValue &each : json["fixedSegments"].toArray())
        parts.insert(each["index"].toInt());
    return parts;
}

QPointF Element::labelPoint() const {
    const QList<QPointF> points = this->points();
    if (type() != ElementType::Arrow || points.isEmpty()) return box().center();
    // The middle point, or halfway between the middle two.
    const qsizetype middle = points.size() / 2;
    return points.size() % 2 == 1 ? rotation().map(points[middle]) : middleBefore(middle);
}

QPainterPath Element::outline() const { return rotation().map(unrotated(*this)); }

QRectF Element::bounds() const { return rotation().map(sharpened(*this)).boundingRect(); }

QColor Scene::background() const { return toColor(canvasColor(), Qt::white); }

Grid Scene::storedGrid() const {
    const QJsonValue appState = rest["appState"];
    // Excalidraw's own limits.
    const auto read = [&](const char *key, int fallback) {
        const QJsonValue value = appState[key];
        return value.isDouble() ? std::clamp(qRound(value.toDouble()), 1, 100) : fallback;
    };
    return {read("gridSize", Grid().size), read("gridStep", Grid().step)};
}

std::optional<Grid> Scene::grid() const {
    return rest["appState"]["gridModeEnabled"].toBool() ? std::optional(storedGrid()) : std::nullopt;
}

QList<Element> Scene::visible() const {
    QList<Element> visible;
    std::copy_if(elements.begin(), elements.end(), std::back_inserter(visible),
                 [](const Element &element) { return !element.isDeleted(); });
    QHash<QString, Element> arrows;
    for (const Element &element : std::as_const(visible))
        if (element.type() == ElementType::Arrow && element.points().size() > 1) arrows.insert(element.id(), element);
    for (Element &label : visible) {
        const auto arrow = arrows.constFind(label.containerId());
        // A label the writer dragged along its arrow keeps its place.
        if (arrow == arrows.constEnd() || label.json["labelPosition"].isDouble()) continue;
        const QPointF corner = arrow->labelPoint() - QPointF(label.box().width(), label.box().height()) / 2;
        label.json["x"] = corner.x();
        label.json["y"] = corner.y();
    }
    return visible;
}

QRectF Scene::bounds() const {
    // Uniting rectangles would ignore dots, which have no size.
    QPolygonF corners;
    for (const Element &element : visible()) {
        const QRectF bounds = element.bounds();
        const qreal name = element.type() == ElementType::Frame ? frameNameHeight : 0;
        corners << bounds.topLeft() - QPointF(0, name) << bounds.bottomRight();
    }
    return corners.boundingRect();
}

std::optional<Scene> parseScene(const QString &json) {
    Scene scene{{}, QJsonDocument::fromJson(json.toUtf8()).object()};
    const QJsonValue elements = scene.rest.take("elements");
    if (!elements.isArray()) return std::nullopt;
    for (const QJsonValue &element : elements.toArray()) {
        if (!element.isObject()) return std::nullopt;
        scene.elements.append({element.toObject()});
    }
    return scene;
}

QString toJson(const Scene &scene) {
    QJsonArray elements;
    for (const Element &element : scene.elements)
        elements.append(element.json);
    QJsonObject json = scene.rest;
    json["elements"] = elements;
    return QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
}

} // namespace excalidraw

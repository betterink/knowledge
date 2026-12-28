#pragma once
#include <QtCore/QHash>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QPainterPath>
#include <QtGui/QTransform>
#include <QtQml/qqmlregistration.h>
#include <optional>
#include <set>

namespace excalidraw {

// Unknown elements are kept as read and never drawn.
enum class ElementType { Rectangle, Ellipse, Diamond, Line, Arrow, Freedraw, Text, Image, Frame, Unknown };
enum class StrokeStyle { Solid, Dashed, Dotted };
enum class FillStyle { Solid, Hachure, CrossHatch };

// The keys of Style that show on a type.
QStringList styleKeysOf(ElementType type);

// Excalidraw's key for what an end of an arrow is bound to.
constexpr const char *bindingKey(bool isStart) { return isStart ? "startBinding" : "endBinding"; }

// An element as read, so keys unknown here survive a save.
struct Element {
    QJsonObject json;

    QString id() const { return json["id"].toString(); }
    ElementType type() const;
    bool isDeleted() const { return json["isDeleted"].toBool(); }
    // Whether the writer sees it and may change it.
    bool isEditable() const { return type() != ElementType::Unknown && !isLocked(); }
    bool isLocked() const { return json["locked"].toBool(); }
    // The outermost group it is in, or empty.
    QString groupId() const;
    // The frame that holds it, or empty.
    QString frameId() const { return json["frameId"].toString(); }
    // Clockwise radians about the centre of box().
    qreal angle() const { return json["angle"].toDouble(); }
    QColor strokeColor() const;
    QColor backgroundColor() const;
    // Whether its background shows; lines must end where they start.
    bool isFilled() const;
    qreal strokeWidth() const { return json["strokeWidth"].toDouble(2); }
    StrokeStyle strokeStyle() const;
    FillStyle fillStyle() const;
    QStringList styleKeys() const { return styleKeysOf(type()); }
    // What it has for a key of Style, in the words of Style.
    QJsonValue style(const QString &key) const;
    // From 0 to 1.
    qreal opacity() const { return json["opacity"].toDouble(100) / 100; }

    // Scene coordinates before rotation; only of lines, arrows and freedraw.
    QList<QPointF> points() const;
    // One per point, or none when the pen reported none.
    QList<qreal> pressures() const;
    // Excalidraw's name for the arrowhead, or empty.
    QString startArrowhead() const { return json["startArrowhead"].toString(); }
    QString endArrowhead() const { return json["endArrowhead"].toString(); }

    // Of an arrow that Excalidraw leads level and upright.
    bool isElbowed() const { return json["elbowed"].toBool(); }
    // The shape an arrow's end is bound to, or empty.
    QString boundTo(bool isStart) const { return json[bindingKey(isStart)]["elementId"].toString(); }

    // Text as wrapped by Excalidraw.
    QString text() const { return json["text"].toString(); }
    // Text as typed; Obsidian's plugin keeps links only in rawText.
    QString typedText() const { return json["rawText"].toString(json["originalText"].toString(text())); }
    qreal fontSize() const { return json["fontSize"].toDouble(20); }
    // Excalidraw's font number.
    int fontFamily() const { return json["fontFamily"].toInt(); }
    // A multiple of the font size.
    qreal lineHeight() const { return json["lineHeight"].toDouble(1.25); }
    Qt::Alignment textAlign() const;
    // The shape or arrow a text labels, or empty.
    QString containerId() const { return json["containerId"].toString(); }
    // Where it leads, or empty.
    QString link() const { return json["link"].toString(); }
    // Names the file of an image.
    QString fileId() const { return json["fileId"].toString(); }

    // The extent before rotation.
    QRectF box() const;
    void setBox(const QRectF &box);
    // Turns the unrotated element into place.
    QTransform rotation() const;
    // Halfway along a line to this point from the one before.
    QPointF middleBefore(qsizetype index) const;
    // The parts of an elbow arrow that its writer fixed, counted by their last point.
    std::set<qsizetype> fixedParts() const;
    // Where Excalidraw centres its label.
    QPointF labelPoint() const;
    // The rotated geometry, without the width of its stroke.
    QPainterPath outline() const;
    QRectF bounds() const;
    friend bool operator==(const Element &a, const Element &b) { return a.json == b.json; }
    friend bool operator!=(const Element &a, const Element &b) { return !(a == b); }
};

using ElementIds = std::set<QString>;

// How far a frame's name reaches above it.
constexpr qreal frameNameHeight = 20.5;

struct Grid {
    int size = 20;
    // Every such line is bolder.
    int step = 5;
    friend bool operator==(const Grid &a, const Grid &b) { return a.size == b.size && a.step == b.step; }
};

struct Scene {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawScene)
public:
    // From back to front, deleted ones included.
    QList<Element> elements;
    // Every other key of the file, such as appState and files.
    QJsonObject rest;

    // Of the canvas, as the file names it.
    QString canvasColor() const { return rest["appState"]["viewBackgroundColor"].toString("#ffffff"); }
    QColor background() const;
    // As the file has it, on or off.
    Grid storedGrid() const;
    // Nothing while it is off.
    std::optional<Grid> grid() const;
    // Arrow labels are placed on their arrow, as Excalidraw does.
    QList<Element> visible() const;
    // Of the visible elements and the names of frames; null when there are none.
    QRectF bounds() const;
    friend bool operator==(const Scene &a, const Scene &b) { return a.elements == b.elements && a.rest == b.rest; }
    friend bool operator!=(const Scene &a, const Scene &b) { return !(a == b); }
};

// Files that a scene names but does not hold, loaded by its host.
struct Pictures {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawPictures)
public:
    // By file ID; any may be a smaller copy.
    QHash<QString, QImage> files;
    // How large each known file is, in pixels.
    QHash<QString, QSizeF> sizes;
};

// Clockwise by radians; exactly nothing for 0.
QTransform turnAbout(QPointF centre, qreal angle);

// A colour as Excalidraw's files name it.
QColor toColor(const QString &css, const QColor &fallback);

// Nothing when the text is not an Excalidraw scene.
std::optional<Scene> parseScene(const QString &json);
QString toJson(const Scene &scene);

} // namespace excalidraw

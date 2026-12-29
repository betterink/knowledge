#pragma once
#include "Scene.h"
#include <optional>
#include <variant>

namespace excalidraw {
Q_NAMESPACE
QML_NAMED_ELEMENT(Excalidraw)

// The shapes a writer can add.
enum class Shape { Rectangle, Ellipse, Diamond, Line, Arrow };
Q_ENUM_NS(Shape)

// Where an element goes among those above and below it.
enum class Order { ToBack, Backward, Forward, ToFront };
Q_ENUM_NS(Order)

// Excalidraw's number for the font it starts with.
constexpr int excalifont = 5;

// How a new element looks, in Excalidraw's own values.
struct Style {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawStyle)
    QML_STRUCTURED_VALUE
    Q_PROPERTY(QString strokeColor MEMBER strokeColor)
    Q_PROPERTY(QString backgroundColor MEMBER backgroundColor)
    Q_PROPERTY(qreal strokeWidth MEMBER strokeWidth)
    Q_PROPERTY(QString strokeStyle MEMBER strokeStyle)
    Q_PROPERTY(QString fillStyle MEMBER fillStyle)
    // Only of texts.
    Q_PROPERTY(qreal fontSize MEMBER fontSize)
    // From 0 to 100.
    Q_PROPERTY(int opacity MEMBER opacity)
    // Only of texts; labels start out centred.
    Q_PROPERTY(int fontFamily MEMBER fontFamily)
    Q_PROPERTY(QString textAlign MEMBER textAlign)
    // Not of arrows; sharp or round.
    Q_PROPERTY(QString edges MEMBER edges)
    // Excalidraw's sloppiness from 0 to 2.
    Q_PROPERTY(int roughness MEMBER roughness)
    // Only of arrows; sharp, round or elbow.
    Q_PROPERTY(QString arrowType MEMBER arrowType)
    // Only of arrows; Excalidraw's name or none.
    Q_PROPERTY(QString startArrowhead MEMBER startArrowhead)
    Q_PROPERTY(QString endArrowhead MEMBER endArrowhead)
public:
    QString strokeColor = "#1e1e1e";
    QString backgroundColor = "transparent";
    qreal strokeWidth = 2;
    QString strokeStyle = "solid";
    QString fillStyle = "solid";
    qreal fontSize = 20;
    int opacity = 100;
    int fontFamily = excalifont;
    QString textAlign = "left";
    QString edges = "round";
    int roughness = 0;
    QString arrowType = "round";
    QString startArrowhead = "none";
    QString endArrowhead = "arrow";
    friend bool operator==(const Style &a, const Style &b) {
        return a.strokeColor == b.strokeColor && a.backgroundColor == b.backgroundColor
               && a.strokeWidth == b.strokeWidth && a.strokeStyle == b.strokeStyle && a.fillStyle == b.fillStyle
               && a.fontSize == b.fontSize && a.opacity == b.opacity && a.fontFamily == b.fontFamily
               && a.textAlign == b.textAlign && a.edges == b.edges && a.roughness == b.roughness
               && a.arrowType == b.arrowType && a.startArrowhead == b.startArrowhead
               && a.endArrowhead == b.endArrowhead;
    }
};

// What a selection turns about.
struct Pivot {
    QPointF centre;
    // How far a shape on its own is turned already.
    qreal angle = 0;
};

// A box around a selection, turned about its centre.
struct SelectionFrame {
    QRectF box;
    // Clockwise radians.
    qreal angle = 0;
};

// An image being cropped, as one step to undo.
struct Cropping {
    // The size of its picture, as the file has it.
    QSizeF original;
    bool isChanged = false;
    friend bool operator==(const Cropping &a, const Cropping &b) {
        return a.original == b.original && a.isChanged == b.isChanged;
    }
};

struct SceneState {
    Scene scene;
    // Scenes before and after this one, the nearest last.
    QList<Scene> undo, redo;
    // Visible elements, whole groups and labelled shapes at a time.
    ElementIds selection;
    // Of line(), while it has points to spare.
    std::optional<qsizetype> point = {};
    // Of image(), until any other edit.
    std::optional<Cropping> cropping = {};
    QRectF selectionBounds() const;
    // As in Excalidraw, a shape on its own turns it along.
    SelectionFrame selectionFrame() const;
    // Each style key of the selection, null where elements differ.
    QJsonObject selectionStyle() const;
    // Nothing for frames and lone elbow arrows, which never turn.
    std::optional<Pivot> pivot() const;
    // The line or arrow that is selected alone.
    std::optional<Element> line() const;
    // What is selected on its own, but for its label.
    std::optional<Element> alone() const;
    // The image that is selected alone.
    std::optional<Element> image() const;
    // What a copy takes: the selection and what its frames hold.
    QList<Element> copied() const;
    // Whether the selection holds several units; no frame is grouped with its contents.
    bool canGroup() const;
    bool canUngroup() const;
    bool hasLocked() const;
    // The topmost locked element within radius, or empty.
    QString lockedAt(QPointF point, qreal radius) const;
    // How many whole groups and shapes can be aligned; none beside a frame.
    int alignable() const;
    friend bool operator==(const SceneState &a, const SceneState &b) {
        return a.scene == b.scene && a.undo == b.undo && a.redo == b.redo && a.selection == b.selection
               && a.point == b.point && a.cropping == b.cropping;
    }
};

// Points in scene coordinates; one pressure from 0 to 1 per point, or none.
struct AddFreedraw {
    QList<QPointF> points;
    QList<qreal> pressures;
    Style style = {};
};
// A line or arrow runs between the points; other shapes fill their box.
// An arrow's end binds to a shape within reach of it.
struct AddShape {
    Shape shape;
    QPointF from, to;
    Style style = {};
    qreal reach = 0;
    // Of its strokes; any when there is none.
    std::optional<int> seed = {};
};
// Fills its box and takes in the shapes that lie wholly inside.
struct AddFrame {
    QPointF from, to;
    int opacity = 100;
};
// Runs from its position to where it is aligned; a label is broken, centred and grows its shape.
struct AddText {
    QPointF position;
    QString text;
    Style style = {};
    // The shape or arrow without a label that it labels, or empty.
    QString containerId = {};
};
// Changes the words of a text or the name of a frame.
// Without any the text is deleted and the frame has its default name.
struct SetText {
    QString id;
    QString text;
};
// Deletes what the path passes within radius of; frames go with their contents.
struct Erase {
    QList<QPointF> path;
    qreal radius;
    // The part of the scene the writer sees; null for all of it.
    QRectF shown = {};
};
// Selects the topmost element within radius, or nothing.
struct Select {
    QPointF point;
    qreal radius;
};
// Adds the topmost element within radius, or takes it out.
struct ToggleSelect {
    QPointF point;
    qreal radius;
};
// Selects what the loop crosses or goes around.
struct SelectInside {
    QList<QPointF> loop;
};
struct ClearSelection {};
// Arrows bound to what moves or resizes keep their ends on it.
// Arrows that leave the reach of a shape that stays let go of it.
// Frames take their contents along.
struct MoveSelection {
    qreal dx, dy;
    qreal reach = 0;
};
// Scales along selectionFrame(), away from its corner.
// Evenly for text, images and turned elements among several.
// Frames leave their contents in place.
struct ResizeSelection {
    Qt::Corner anchor;
    qreal scaleX, scaleY;
    qreal reach = 0;
};
// Changes these keys of Style wherever the selection shows them; texts are laid out again.
struct SetStyle {
    QJsonObject style;
};
// Frames deleted alone leave their contents, which are then selected.
struct DeleteSelection {};
// Selects copies, which lie right above what they copy.
struct DuplicateSelection {};
// One step passes a whole group, frame or labelled shape.
// What moves without its frame stays among the frame's contents.
struct OrderSelection {
    Order to;
};
// Brings the selection together where its topmost element lies.
struct GroupSelection {};
// Takes only the outermost groups apart.
struct UngroupSelection {};
// Locks the selection, which is then empty; frames go with their contents.
struct LockSelection {};
// Selects what it unlocks.
struct UnlockAll {};
// Lines up whole groups and shapes; arrows between them follow.
struct AlignSelection {
    Qt::Orientation along;
    // From 0 for the first edges to 1 for the last.
    qreal at;
};
// Evens out the gaps, or the centres when there is no room.
struct DistributeSelection {
    Qt::Orientation along;
};
// Mirrors all but words; arrows on their own only swap their heads.
struct FlipSelection {
    Qt::Orientation along;
};
struct Undo {};
struct Redo {};
// Obsidian's plugin adds images no longer than this.
constexpr qreal longestImage = 500;
// Shows a file around a point, at its own size or shrunk to longestImage, and selects it.
struct AddImage {
    // Ids the plugin cannot read back add nothing.
    QString fileId;
    QPointF center;
    // Of the picture, in pixels.
    QSizeF size;
    int opacity = 100;
};
// Clockwise radians about pivot(). Arrows let go of the shapes that stay.
struct RotateSelection {
    qreal angle;
};
// Moves a point of line(), or puts a new one before the point there.
// An end binds or lets go where it lands, and closes the line on its other end.
// Of an elbow arrow only the ends move, and the rest is led there anew.
struct MovePoint {
    qsizetype index;
    QPointF to;
    bool isNew = false;
    qreal reach = 0;
};
// Moves the part of an elbow arrow before the point there sideways, and fixes it.
// Its other parts follow, and one in line with the next is free again.
struct MovePart {
    qsizetype index;
    QPointF to;
};
// Leads a fixed part and its free neighbours anew.
struct FreePart {
    qsizetype index;
};
// Chooses a point of line(), unless it has only two.
struct SelectPoint {
    qsizetype index;
};
// Takes the chosen point out and chooses the one before.
struct RemovePoint {};
// Adds copies of these on top, with their middle there or beside those pasted before, and selects them.
struct Paste {
    QList<Element> elements;
    QPointF middle;
};
// Unlocks an element with its group and what it holds, and selects them.
struct Unlock {
    QString id;
};
// Paints the canvas behind every element.
struct SetCanvasColor {
    QString color;
};
// Shows the grid that drawing, moving and resizing snap to; no step to undo.
struct SetGrid {
    bool isOn;
};
// Gives alone() a link on one line, or none if it is empty.
struct SetLink {
    QString link;
};
// Starts to crop image(); original is its file's size.
struct StartCrop {
    QSizeF original;
};
// Moves these edges, or without any the picture behind them.
struct CropImage {
    Qt::Edges edges;
    QPointF by;
};
using Edit = std::variant<AddFreedraw, AddShape, AddFrame, AddText, SetText, Erase, Select, ToggleSelect, SelectInside,
                          ClearSelection, MoveSelection, ResizeSelection, SetStyle, DeleteSelection, DuplicateSelection,
                          OrderSelection, GroupSelection, UngroupSelection, LockSelection, UnlockAll, AlignSelection,
                          DistributeSelection, FlipSelection, Undo, Redo, RotateSelection, AddImage, MovePoint,
                          SelectPoint, RemovePoint, Paste, Unlock, SetCanvasColor, SetGrid, SetLink, StartCrop,
                          CropImage, MovePart, FreePart>;

struct SceneAction {
    Edit edit;
    // The time and chance the edit uses, so that reducing repeats.
    qint64 epochMs;
    quint32 seed;
};

SceneState reduce(SceneState state, const SceneAction &action);

} // namespace excalidraw

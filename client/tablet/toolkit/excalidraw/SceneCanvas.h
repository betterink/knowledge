#pragma once
#include "SceneSnap.h"
#include "SceneStore.h"
#include "SceneView.h"
#include <QtCore/QPointer>
#include <optional>
#include <variant>

namespace excalidraw {

// What the pen can hold a selection by besides a corner; the knob turns it.
struct Middle {};
struct Knob {};
// A point of a line, or a new one before the point there.
struct LinePoint {
    qsizetype index;
    bool isNew;
};
// Of MovePart; a tap frees a fixed one.
struct ElbowPart {
    qsizetype index;
    bool isFixed;
};
// The same as those of CropImage.
struct CropEdges {
    Qt::Edges edges;
};
using Grip = std::variant<Middle, Qt::Corner, Knob, LinePoint, ElbowPart, CropEdges>;

struct Handle {
    Grip grip;
    // In item coordinates.
    QPointF at;
    // For a point that Delete takes, or a part that is fixed.
    bool isFilled = false;
};

struct Grab {
    QPointF from, to;
    Grip grip;
    // What the hold changes, as it was and as it shows now.
    SceneState held, now;
    // Those in held that stay: frames, and what elbow arrows go around or bind to.
    ElementIds still;
    // How far beside a shape its arrows may end.
    qreal reach;
    // Nothing unless the selection moves in line with other shapes.
    Snapping snapping = {};
    Alignment aligned = {};
    bool isMoved() const { return to != from; }
};

// A text to write or change where the pen landed.
struct Write {
    QPointF at;
};

// A place for an image that the host is yet to choose.
struct Place {
    QPointF at;
};

// A place whose colour the pen picks.
struct Pick {
    QPointF at;
};

// What the pen is making; nothing while it is up.
using Gesture =
    std::variant<std::monostate, AddFreedraw, AddShape, AddFrame, Erase, SelectInside, Grab, Write, Place, Pick>;

// Paints each pen contact, then stores it as one edit.
class SceneCanvas : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(SceneCanvas)
    Q_PROPERTY(excalidraw::SceneStore *store READ store WRITE setStore NOTIFY changed)
    // Lies under this item and has its size.
    Q_PROPERTY(excalidraw::SceneView *view MEMBER m_view NOTIFY changed)
    // The store's scene without what the pen holds.
    Q_PROPERTY(excalidraw::Scene scene READ scene NOTIFY sceneChanged)
    // Taken up by the next gesture, like the style.
    Q_PROPERTY(Tool tool MEMBER m_tool NOTIFY toolChanged)
    Q_PROPERTY(excalidraw::Style style MEMBER m_style NOTIFY changed)
    // The keys of style that show on what the tool draws.
    Q_PROPERTY(QStringList styleKeys READ styleKeys NOTIFY toolChanged)
    // Moves the selection in line with the shapes around it.
    Q_PROPERTY(bool snapsToObjects MEMBER m_snapsToObjects NOTIFY changed)
    // Whether the pen picks a colour, whatever the tool.
    Q_PROPERTY(bool picksColor MEMBER m_picksColor NOTIFY changed)
    // Item pixels per dp.
    Q_PROPERTY(qreal unit MEMBER m_unit NOTIFY changed)
    Q_PROPERTY(QColor trailColor MEMBER m_trailColor NOTIFY changed)
    // Of the lasso and the box around the selection.
    Q_PROPERTY(QColor guideColor MEMBER m_guideColor NOTIFY changed)
    // Fills the corners that resize the selection.
    Q_PROPERTY(QColor handleColor MEMBER m_handleColor NOTIFY changed)
public:
    enum class Tool { Select, Pen, Eraser, Rectangle, Ellipse, Diamond, Line, Arrow, Text, Frame, Hand, Image };
    Q_ENUM(Tool)
    using QQuickPaintedItem::QQuickPaintedItem;
    SceneStore *store() const { return m_store; }
    void setStore(SceneStore *store);
    Scene scene() const;
    QStringList styleKeys() const;
    // Starts a gesture or carries it on, in item coordinates.
    Q_INVOKABLE void addSample(QPointF position, qreal pressure);
    // Hands the gesture to the store.
    Q_INVOKABLE void finish();
    Q_INVOKABLE void cancel();
    void paint(QPainter *painter) override;
signals:
    void changed();
    void toolChanged();
    void sceneChanged();
    // The pen chose a text, a shape to label or a place for a new text.
    void textChosen(const excalidraw::TextTarget &target);
    // The pen chose where the next image goes, in scene coordinates.
    void imageWanted(QPointF at);
    // The pen picked a colour, as Excalidraw's files name it.
    void colorPicked(const QString &color);
    // The pen tapped a locked element where nothing else lies, in item coordinates.
    void lockedChosen(const QString &id, QPointF at);
    // The pen tapped the mark of a link, in item coordinates.
    void linkChosen(const QString &link, QPointF at);
protected:
    // Moves what the pen holds, once a frame.
    void updatePolish() override;
private:
    Gesture begin(QPointF at, qreal pressure);
    Gesture beginSelect(QPointF at);
    // Adds what lies there to the selection, takes it out or opens its text.
    void tap(const Select &select);
    // The locked element that a gesture tapped, or empty.
    QString tappedLock(const Gesture &done) const;
    // The link whose mark lies there, in scene coordinates, or empty.
    QString linkAt(QPointF at) const;
    Gesture drop();
    // Brings the view and the frame up to date.
    void settle();
    // Shows the whole picture behind a crop.
    void uncover(const SceneState &state);
    // The frame around a box in item coordinates, before it turns.
    QRectF frame(const QRectF &box) const;
    // Turns what belongs to a frame into place.
    QTransform turned(const SelectionFrame &around) const;
    // As in Excalidraw, a line of two points has none.
    bool hasFrame() const;
    // Above the turned frame, or below it where there is no room.
    QPointF knob() const;
    // Brings a new shape up to date and outlines the shape that would take a dragged end.
    void aim();
    // What shows of the selection to hold it by.
    QList<Handle> handles() const;
    void repaint(const QRectF &area);
    QPointer<SceneStore> m_store;
    QPointer<SceneView> m_view;
    Tool m_tool = Tool::Pen;
    Style m_style;
    qreal m_unit = 1;
    bool m_snapsToObjects = false, m_picksColor = false;
    QColor m_trailColor = Qt::gray, m_guideColor = Qt::black, m_handleColor = Qt::white;
    // Of the selection as shown, in scene coordinates.
    SelectionFrame m_frame;
    bool m_canTurn = false;
    // Whose points can be moved, as shown.
    std::optional<Element> m_line;
    // The chosen one of them.
    std::optional<qsizetype> m_point;
    // The whole picture of the image being cropped, as shown.
    std::optional<Element> m_whole;
    // The outlined shape, as the store has it.
    std::optional<Element> m_target;
    // The shape being drawn, as the store would add it.
    std::optional<Element> m_drawn;
    // What it can line up with, and does now.
    Beside m_beside;
    Alignment m_aligned;
    // Of the store's scene.
    QList<Element> m_frames;
    // What the frame around the ink being drawn leaves of it, from 0 to 1.
    qreal m_inkOpacity = 1;
    // Where locked elements are marked, in scene coordinates.
    QList<QPointF> m_locks;
    // What shows the mark of its link; the selection does not.
    QList<Element> m_linked;
    // The link whose mark the pen landed on, or empty.
    QString m_link;
    Gesture m_gesture;
};

} // namespace excalidraw

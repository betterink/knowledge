#pragma once
#include "SceneStore.h"
#include "SceneView.h"
#include <QtCore/QPointer>
#include <variant>

namespace excalidraw {

// What the pen is making; nothing while it is up.
using Gesture = std::variant<std::monostate, AddFreedraw, AddShape, Erase>;

// Paints each pen contact, then stores it as one edit.
class SceneCanvas : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(SceneCanvas)
    Q_PROPERTY(excalidraw::SceneStore *store MEMBER m_store NOTIFY changed)
    // Lies under this item and has its size.
    Q_PROPERTY(excalidraw::SceneView *view MEMBER m_view NOTIFY changed)
    // Taken up by the next gesture, like the style.
    Q_PROPERTY(Tool tool MEMBER m_tool NOTIFY toolChanged)
    Q_PROPERTY(excalidraw::Style style MEMBER m_style NOTIFY changed)
    // In item pixels, whatever the zoom.
    Q_PROPERTY(qreal eraserRadius MEMBER m_eraserRadius NOTIFY changed)
    Q_PROPERTY(QColor trailColor MEMBER m_trailColor NOTIFY changed)
public:
    enum class Tool { Pen, Eraser, Rectangle, Ellipse, Diamond, Line, Arrow };
    Q_ENUM(Tool)
    using QQuickPaintedItem::QQuickPaintedItem;
    // Starts a gesture or carries it on, in item coordinates.
    Q_INVOKABLE void addSample(QPointF position, qreal pressure);
    // Hands the gesture to the store.
    Q_INVOKABLE void finish();
    Q_INVOKABLE void cancel();
    void paint(QPainter *painter) override;
signals:
    void changed();
    void toolChanged();
private:
    Gesture begin(QPointF at, qreal pressure) const;
    void repaint(const QRectF &area);
    QPointer<SceneStore> m_store;
    QPointer<SceneView> m_view;
    Tool m_tool = Tool::Pen;
    Style m_style;
    qreal m_eraserRadius = 10;
    QColor m_trailColor = Qt::gray;
    Gesture m_gesture;
};

} // namespace excalidraw

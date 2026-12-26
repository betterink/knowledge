#pragma once
#include "SceneStore.h"
#include "SceneView.h"
#include <QtCore/QPointer>
#include <variant>

namespace excalidraw {

// What the pen is making; nothing while it is up.
using Gesture = std::variant<std::monostate, AddFreedraw>;

// Paints each pen contact, then stores it as one edit.
class SceneCanvas : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(SceneCanvas)
    Q_PROPERTY(excalidraw::SceneStore *store MEMBER m_store NOTIFY changed)
    // Lies under this item and has its size.
    Q_PROPERTY(excalidraw::SceneView *view MEMBER m_view NOTIFY changed)
    // Taken up by the next gesture.
    Q_PROPERTY(excalidraw::Style style MEMBER m_style NOTIFY changed)
public:
    using QQuickPaintedItem::QQuickPaintedItem;
    // Starts a gesture or carries it on, in item coordinates.
    Q_INVOKABLE void addSample(QPointF position, qreal pressure);
    // Hands the gesture to the store.
    Q_INVOKABLE void finish();
    Q_INVOKABLE void cancel();
    void paint(QPainter *painter) override;
signals:
    void changed();
private:
    void repaint(const QRectF &area);
    QPointer<SceneStore> m_store;
    QPointer<SceneView> m_view;
    Style m_style;
    Gesture m_gesture;
};

} // namespace excalidraw

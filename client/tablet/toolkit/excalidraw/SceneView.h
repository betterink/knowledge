#pragma once
#include "Scene.h"
#include "Viewport.h"
#include <QtQuick/QQuickPaintedItem>

namespace excalidraw {

// Shows a scene through a viewport and repaints only what changed in it.
class SceneView : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(excalidraw::Scene scene READ scene WRITE setScene NOTIFY sceneChanged)
    // Images show grey until their picture is here.
    Q_PROPERTY(excalidraw::Pictures pictures READ pictures WRITE setPictures NOTIFY picturesChanged)
    // Of the scene's grid, which shows only in a color.
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY gridColorChanged)
    // Item pixels per scene unit.
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY viewportChanged)
    // The scene point at the item's top left corner.
    Q_PROPERTY(QPointF offset READ offset WRITE setOffset NOTIFY viewportChanged)
public:
    // Scene units left blank around a fitted scene, as Excalidraw exports it.
    static constexpr qreal padding = 10;
    // Excalidraw's own limits.
    static constexpr qreal minZoom = 0.1, maxZoom = 30;

    explicit SceneView(QQuickItem *parent = nullptr);
    const Scene &scene() const { return m_scene; }
    void setScene(const Scene &scene);
    const Pictures &pictures() const { return m_pictures; }
    void setPictures(const Pictures &pictures);
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal zoom) { setViewport(zoom, m_offset); }
    QPointF offset() const { return m_offset; }
    void setOffset(QPointF offset) { setViewport(m_zoom, offset); }
    // Shows the scene's whole width from its top, zoomed in no further than most.
    Q_INVOKABLE void fit(qreal most = 1);
    // Shows the whole scene, zoomed in no further than most.
    Q_INVOKABLE void center(qreal most = 1);
    // Keeps the scene point in the middle where it is.
    Q_INVOKABLE void zoomBy(qreal factor);
    // Follow a PinchGesture from its start; cancel goes back there.
    Q_INVOKABLE void startPinch() { m_beforePinch = {m_zoom, m_offset}; }
    Q_INVOKABLE void pinch(qreal scale, QPointF centre, QPointF translation);
    Q_INVOKABLE void cancelPinch() { setViewport(m_beforePinch.zoom, m_beforePinch.offset); }
    Q_INVOKABLE QPointF toScene(QPointF position) const { return m_offset + position / m_zoom; }
    QTransform toItem() const { return QTransform::fromScale(m_zoom, m_zoom).translate(-m_offset.x(), -m_offset.y()); }
    void paint(QPainter *painter) override;
signals:
    void sceneChanged();
    void picturesChanged();
    void gridColorChanged();
    void viewportChanged();
protected:
    void geometryChange(const QRectF &next, const QRectF &old) override;
private:
    void setViewport(qreal zoom, QPointF offset);
    // Names the whole item, as a later update of a part would narrow a bare update().
    void repaint() { update(boundingRect().toAlignedRect()); }
    // Repaints a part of the scene, unless it is null.
    void repaint(const QRectF &part);
    // The height the whole scene takes at this zoom.
    void updateHeight() { setImplicitHeight((m_scene.bounds().height() + 2 * padding) * m_zoom); }
    Scene m_scene;
    Pictures m_pictures;
    QColor m_gridColor = Qt::transparent;
    qreal m_zoom = 1;
    QPointF m_offset;
    Viewport m_beforePinch;
};

} // namespace excalidraw

#include "SceneView.h"
#include "ScenePainter.h"
#include <QtCore/QHash>
#include <algorithm>

namespace excalidraw {
namespace {

// Where the scenes look different, in scene coordinates.
QRectF changedBounds(const Scene &from, const Scene &to) {
    const QList<Element> before = from.visible();
    QHash<QString, qsizetype> places;
    for (qsizetype i = 0; i < before.size(); ++i)
        places.insert(before[i].id(), i);
    QRectF changed;
    qsizetype top = -1;
    for (const Element &element : to.visible()) {
        const qsizetype place = places.value(element.id(), -1);
        // A lower place than the last one means the order changed.
        if (place > top && before[place] == element) {
            top = place;
            places.remove(element.id());
        } else changed |= paintedBounds(element);
    }
    for (const qsizetype place : std::as_const(places))
        changed |= paintedBounds(before[place]);
    return changed;
}

} // namespace

SceneView::SceneView(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setFillColor(m_scene.background());
    updateHeight();
}

void SceneView::setScene(const Scene &scene) {
    if (m_scene == scene) return;
    const QRectF changed = toItem().mapRect(changedBounds(m_scene, scene));
    m_scene = scene;
    updateHeight();
    if (fillColor() != m_scene.background()) {
        setFillColor(m_scene.background());
        repaint();
    }
    if (!changed.isNull()) update(changed.toAlignedRect().adjusted(-1, -1, 1, 1));
    emit sceneChanged();
}

void SceneView::fit(qreal most) {
    const QRectF bounds = m_scene.bounds();
    const qreal zoom = std::min(most, width() / (bounds.width() + 2 * padding));
    if (zoom > 0) setViewport(zoom, bounds.topLeft() - QPointF(padding, padding));
}

void SceneView::center(qreal most) {
    const QRectF area = m_scene.bounds().adjusted(-padding, -padding, padding, padding);
    const qreal zoom = std::min({most, width() / area.width(), height() / area.height()});
    if (zoom > 0) setViewport(zoom, area.center() - QPointF(width(), height()) / 2 / zoom);
}

void SceneView::zoomBy(qreal factor) {
    const QPointF middle(width() / 2, height() / 2);
    // Excalidraw's own limits.
    const qreal zoom = std::clamp(m_zoom * factor, 0.1, 30.);
    setViewport(zoom, toScene(middle) - middle / zoom);
}

void SceneView::setViewport(qreal zoom, QPointF offset) {
    if (m_zoom == zoom && m_offset == offset) return;
    m_zoom = zoom;
    m_offset = offset;
    updateHeight();
    repaint();
    emit viewportChanged();
}

void SceneView::geometryChange(const QRectF &next, const QRectF &old) {
    QQuickPaintedItem::geometryChange(next, old);
    // A resized item starts from a blank picture.
    if (next.size() != old.size()) repaint();
}

void SceneView::paint(QPainter *painter) { paintScene(*painter, m_scene, toItem()); }

} // namespace excalidraw

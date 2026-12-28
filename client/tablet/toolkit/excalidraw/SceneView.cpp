#include "SceneView.h"
#include "ScenePainter.h"
#include <QtCore/QHash>
#include <QtCore/QLineF>
#include <QtCore/QtMath>
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>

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

void paintGrid(QPainter &painter, const Grid &grid, const QTransform &toItem, const QRectF &area, const QColor &color) {
    const QRectF shown = toItem.inverted().mapRect(area);
    // As in Excalidraw, lines this close leave only the bolder ones.
    const bool isDense = grid.size * toItem.m11() < 10;
    const auto paint = [&](qreal from, qreal to, const auto &lineAt) {
        for (int i = qCeil(from / grid.size); i * grid.size <= to; ++i) {
            const bool isBold = grid.step > 1 && i % grid.step == 0;
            if (isDense && !isBold) continue;
            painter.setPen(QPen(color, 1, isBold ? Qt::SolidLine : Qt::DotLine));
            painter.drawLine(lineAt(i * grid.size));
        }
    };
    paint(shown.left(), shown.right(), [&](qreal at) {
        const qreal x = std::floor(toItem.map(QPointF(at, 0)).x());
        return QLineF(x, area.top(), x, area.bottom());
    });
    paint(shown.top(), shown.bottom(), [&](qreal at) {
        const qreal y = std::floor(toItem.map(QPointF(0, at)).y());
        return QLineF(area.left(), y, area.right(), y);
    });
}

} // namespace

SceneView::SceneView(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setFillColor(m_scene.background());
    updateHeight();
}

void SceneView::setScene(const Scene &scene) {
    if (m_scene == scene) return;
    const QRectF changed = changedBounds(m_scene, scene);
    const bool isOtherGrid = !(m_scene.grid() == scene.grid());
    m_scene = scene;
    updateHeight();
    if (isOtherGrid || fillColor() != m_scene.background()) {
        setFillColor(m_scene.background());
        repaint();
    }
    repaint(changed);
    emit sceneChanged();
}

void SceneView::setPictures(const Pictures &pictures) {
    const auto of = [](const Pictures &pictures, const Element &image) {
        return pictures.files.value(image.fileId()).cacheKey();
    };
    QRectF changed;
    for (const Element &element : m_scene.visible())
        if (of(pictures, element) != of(m_pictures, element)) changed |= paintedBounds(element);
    m_pictures = pictures;
    repaint(changed);
    emit picturesChanged();
}

void SceneView::repaint(const QRectF &part) {
    if (!part.isNull()) update(toItem().mapRect(part).toAlignedRect().adjusted(-1, -1, 1, 1));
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
    const auto [zoom, offset] = pinched({m_zoom, m_offset}, factor, {width() / 2, height() / 2}, {}, minZoom, maxZoom);
    setViewport(zoom, offset);
}

void SceneView::pinch(qreal scale, QPointF centre, QPointF translation) {
    const auto [zoom, offset] = pinched(m_beforePinch, scale, centre, translation, minZoom, maxZoom);
    setViewport(zoom, offset);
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

void SceneView::paint(QPainter *painter) {
    if (const std::optional<Grid> grid = m_scene.grid(); grid && m_gridColor.alpha() > 0)
        paintGrid(*painter, *grid, toItem(), boundingRect(), m_gridColor);
    paintScene(*painter, m_scene, toItem(), m_pictures);
}

} // namespace excalidraw

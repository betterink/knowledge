#include "SceneCanvas.h"
#include "ScenePainter.h"
#include <QtCore/QLineF>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QStyleHints>
#include <algorithm>
#include <utility>

namespace excalidraw {
namespace {

// What an edit adds, as the store would add it.
Scene added(const Edit &edit) { return reduce({}, {edit, 0, 0}).scene; }

// How far a tap may slip, in item pixels.
qreal slip() { return QGuiApplication::styleHints()->startDragDistance(); }

void extend(std::monostate, QPointF, qreal, qreal) {}

void extend(AddFreedraw &ink, QPointF at, qreal pressure, qreal) {
    // A pen lifts where it last was, without pressure.
    if (at == ink.points.last()) return;
    ink.points.append(at);
    ink.pressures.append(pressure);
}

void extend(AddShape &shape, QPointF at, qreal, qreal slip) {
    if (shape.to != shape.from || QLineF(shape.from, at).length() > slip) shape.to = at;
}

void extend(Erase &erase, QPointF at, qreal, qreal) { erase.path.append(at); }

AddFreedraw part(const AddFreedraw &ink, qsizetype from, qsizetype count) {
    return {ink.points.mid(from, count), ink.pressures.mid(from, count), ink.style};
}

// The part a new sample paints.
std::monostate latest(std::monostate none) { return none; }
AddFreedraw latest(const AddFreedraw &ink) { return part(ink, std::max<qsizetype>(0, ink.points.size() - 2), 2); }
AddShape latest(const AddShape &shape) { return shape; }
Erase latest(const Erase &erase) {
    return {erase.path.mid(std::max<qsizetype>(0, erase.path.size() - 2)), erase.radius};
}

QRectF bounds(std::monostate) { return {}; }
QRectF bounds(const Erase &erase) {
    return QPolygonF(erase.path).boundingRect().adjusted(-erase.radius, -erase.radius, erase.radius, erase.radius);
}
QRectF bounds(const Edit &edit) {
    QRectF all;
    for (const Element &element : added(edit).elements)
        all |= paintedBounds(element);
    return all;
}

QRectF latestBounds(const Gesture &gesture) {
    return std::visit([](const auto &each) { return bounds(latest(each)); }, gesture);
}

// Painting only the ink near a change stays fast.
Scene near(const AddFreedraw &ink, const QRectF &area) {
    const qreal reach = bounds(part(ink, 0, 1)).width() / 2;
    const auto touches = [&](qsizetype i) {
        const QRectF line = QRectF(ink.points[i - 1], ink.points[i]).normalized();
        return line.adjusted(-reach, -reach, reach, reach).intersects(area);
    };
    Scene runs;
    qsizetype from = 0;
    for (qsizetype i = 1; i <= ink.points.size(); ++i) {
        if (i < ink.points.size() && touches(i)) continue;
        if (i - from > 1 || ink.points.size() == 1) runs.elements += added(part(ink, from, i - from)).elements;
        from = i;
    }
    return runs;
}

void paint(QPainter &, std::monostate, const QTransform &, const QColor &) {}
void paint(QPainter &painter, const AddFreedraw &ink, const QTransform &toItem, const QColor &) {
    const QRectF clip = toItem.inverted().mapRect(painter.clipBoundingRect());
    paintScene(painter, painter.hasClipping() ? near(ink, clip) : added(ink), toItem);
}
void paint(QPainter &painter, const AddShape &shape, const QTransform &toItem, const QColor &) {
    paintScene(painter, added(shape), toItem);
}
void paint(QPainter &painter, const Erase &erase, const QTransform &toItem, const QColor &trail) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(toItem, true);
    painter.setPen(QPen(trail, 2 * erase.radius, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (erase.path.size() == 1) painter.drawPoint(erase.path.first());
    else painter.drawPolyline(erase.path);
}

} // namespace

Gesture SceneCanvas::begin(QPointF at, qreal pressure) const {
    switch (m_tool) {
    case Tool::Pen: return AddFreedraw{{at}, {pressure}, m_style};
    case Tool::Eraser: return Erase{{at}, m_eraserRadius / m_view->zoom()};
    case Tool::Rectangle: return AddShape{Shape::Rectangle, at, at, m_style};
    case Tool::Ellipse: return AddShape{Shape::Ellipse, at, at, m_style};
    case Tool::Diamond: return AddShape{Shape::Diamond, at, at, m_style};
    case Tool::Line: return AddShape{Shape::Line, at, at, m_style};
    case Tool::Arrow: return AddShape{Shape::Arrow, at, at, m_style};
    }
    return {};
}

void SceneCanvas::addSample(QPointF position, qreal pressure) {
    const QPointF at = m_view->toScene(position);
    const QRectF before = latestBounds(m_gesture);
    if (std::holds_alternative<std::monostate>(m_gesture)) m_gesture = begin(at, pressure);
    else std::visit([&](auto &gesture) { extend(gesture, at, pressure, slip() / m_view->zoom()); }, m_gesture);
    repaint(before | latestBounds(m_gesture));
}

void SceneCanvas::finish() {
    const Gesture done = m_gesture;
    cancel();
    std::visit(
        [&](const auto &gesture) {
            if constexpr (!std::is_same_v<decltype(gesture), const std::monostate &>) m_store->dispatch(gesture);
        },
        done);
}

void SceneCanvas::cancel() {
    const Gesture dropped = std::exchange(m_gesture, {});
    repaint(std::visit([](const auto &gesture) { return bounds(gesture); }, dropped));
}

void SceneCanvas::repaint(const QRectF &area) {
    if (!area.isNull()) update(m_view->toItem().mapRect(area).toAlignedRect().adjusted(-1, -1, 1, 1));
}

void SceneCanvas::paint(QPainter *painter) {
    std::visit([&](const auto &gesture) { excalidraw::paint(*painter, gesture, m_view->toItem(), m_trailColor); },
               m_gesture);
}

} // namespace excalidraw

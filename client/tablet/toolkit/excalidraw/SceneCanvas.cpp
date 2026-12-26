#include "SceneCanvas.h"
#include "ScenePainter.h"
#include <QtGui/QPainter>
#include <algorithm>
#include <utility>

namespace excalidraw {
namespace {

// What an edit adds, as the store would add it.
Scene added(const Edit &edit) { return reduce({}, {edit, 0, 0}).scene; }

void extend(std::monostate, QPointF, qreal) {}

void extend(AddFreedraw &ink, QPointF at, qreal pressure) {
    // A pen lifts where it last was, without pressure.
    if (at == ink.points.last()) return;
    ink.points.append(at);
    ink.pressures.append(pressure);
}

AddFreedraw part(const AddFreedraw &ink, qsizetype from, qsizetype count) {
    return {ink.points.mid(from, count), ink.pressures.mid(from, count), ink.style};
}

// The part a new sample paints.
std::monostate latest(std::monostate none) { return none; }
AddFreedraw latest(const AddFreedraw &ink) { return part(ink, std::max<qsizetype>(0, ink.points.size() - 2), 2); }

QRectF bounds(std::monostate) { return {}; }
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

void paint(QPainter &, std::monostate, const QTransform &) {}
void paint(QPainter &painter, const AddFreedraw &ink, const QTransform &toItem) {
    const QRectF clip = toItem.inverted().mapRect(painter.clipBoundingRect());
    paintScene(painter, painter.hasClipping() ? near(ink, clip) : added(ink), toItem);
}

} // namespace

void SceneCanvas::addSample(QPointF position, qreal pressure) {
    const QPointF at = m_view->toScene(position);
    const QRectF before = latestBounds(m_gesture);
    if (std::holds_alternative<std::monostate>(m_gesture)) m_gesture = AddFreedraw{{at}, {pressure}, m_style};
    else std::visit([&](auto &gesture) { extend(gesture, at, pressure); }, m_gesture);
    repaint(before | latestBounds(m_gesture));
}

void SceneCanvas::finish() {
    const Gesture done = m_gesture;
    cancel();
    if (const auto *ink = std::get_if<AddFreedraw>(&done)) m_store->dispatch(*ink);
}

void SceneCanvas::cancel() {
    const Gesture dropped = std::exchange(m_gesture, {});
    repaint(std::visit([](const auto &gesture) { return bounds(gesture); }, dropped));
}

void SceneCanvas::repaint(const QRectF &area) {
    if (!area.isNull()) update(m_view->toItem().mapRect(area).toAlignedRect().adjusted(-1, -1, 1, 1));
}

void SceneCanvas::paint(QPainter *painter) {
    std::visit([&](const auto &gesture) { excalidraw::paint(*painter, gesture, m_view->toItem()); }, m_gesture);
}

} // namespace excalidraw

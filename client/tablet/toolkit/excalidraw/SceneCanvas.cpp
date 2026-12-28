#include "SceneCanvas.h"
#include "SceneGeometry.h"
#include "ScenePainter.h"
#include <QtCore/QLineF>
#include <QtCore/QtMath>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QStyleHints>
#include <algorithm>
#include <cmath>
#include <utility>

namespace excalidraw {
namespace {

// What an edit adds, as the store would add it.
Scene added(const Edit &edit) { return reduce({}, {edit, 0, 0}).scene; }

// In dp: the radius of a tap and the eraser, and the size of a handle.
constexpr qreal tapRadius = 10, handleSize = 10;
// In dp, from the frame to the middle of the knob.
constexpr qreal knobGap = 30;
constexpr Qt::Corner corners[] = {Qt::TopLeftCorner, Qt::TopRightCorner, Qt::BottomLeftCorner, Qt::BottomRightCorner};

// The selection and the arrows that follow it.
SceneState held(const SceneState &state) {
    const QList<Element> moved = reduce(state, {MoveSelection{1, 1}, 0, 0}).scene.elements;
    SceneState held{{}, {}, {}, state.selection};
    for (qsizetype i = 0; i < moved.size(); ++i)
        if (moved[i] != state.scene.elements[i]) held.scene.elements.append(state.scene.elements[i]);
    return held;
}

Edit edit(const Grab &grab, Middle) {
    return MoveSelection{grab.to.x() - grab.from.x(), grab.to.y() - grab.from.y(), grab.reach};
}

Edit edit(const Grab &grab, Qt::Corner corner) {
    const QPointF by = grab.to - grab.from;
    const QRectF box = grab.held.selectionBounds();
    const auto anchor = Qt::Corner(Qt::BottomRightCorner - corner);
    const QPointF sides = cornerOf(box, corner) - cornerOf(box, anchor);
    // A corner stops one unit before the anchor.
    const auto scale = [](qreal side, qreal by) { return side == 0 ? 1 : std::max(1 + by / side, 1 / std::abs(side)); };
    return ResizeSelection{anchor, scale(sides.x(), by.x()), scale(sides.y(), by.y()), grab.reach};
}

Edit edit(const Grab &grab, Knob) {
    const Pivot pivot = grab.held.pivot().value_or(Pivot{});
    const auto direction = [&](QPointF at) { return qDegreesToRadians(-QLineF(pivot.centre, at).angle()); };
    // Without a Shift key, it sticks near Excalidraw's steps of 15 degrees.
    constexpr qreal step = M_PI / 12, reach = M_PI / 90;
    const qreal angle = pivot.angle + direction(grab.to) - direction(grab.from);
    const qreal nearest = std::round(angle / step) * step;
    return RotateSelection{(std::abs(angle - nearest) < reach ? nearest : angle) - pivot.angle};
}

Edit edit(const Grab &grab) {
    return std::visit([&](auto grip) { return edit(grab, grip); }, grab.grip);
}

// How far a tap may slip, in item pixels.
qreal slip() { return QGuiApplication::styleHints()->startDragDistance(); }

void extend(std::monostate, QPointF, qreal, qreal) {}

void extend(AddFreedraw &ink, QPointF at, qreal pressure, qreal) {
    // A pen lifts where it last was, without pressure.
    if (at == ink.points.last()) return;
    ink.points.append(at);
    ink.pressures.append(pressure);
}

void drag(QPointF from, QPointF &to, QPointF at, qreal slip) {
    if (to != from || QLineF(from, at).length() > slip) to = at;
}

void extend(AddShape &shape, QPointF at, qreal, qreal slip) { drag(shape.from, shape.to, at, slip); }

void extend(AddFrame &frame, QPointF at, qreal, qreal slip) { drag(frame.from, frame.to, at, slip); }

void extend(Erase &erase, QPointF at, qreal, qreal) { erase.path.append(at); }

void extend(SelectInside &select, QPointF at, qreal, qreal) { select.loop.append(at); }

void extend(Grab &grab, QPointF at, qreal, qreal slip) { drag(grab.from, grab.to, at, slip); }

void extend(Write &, QPointF, qreal, qreal) {}
void extend(Place &, QPointF, qreal, qreal) {}

AddFreedraw part(const AddFreedraw &ink, qsizetype from, qsizetype count) {
    return {ink.points.mid(from, count), ink.pressures.mid(from, count), ink.style};
}

// The part a new sample paints.
std::monostate latest(std::monostate none) { return none; }
AddFreedraw latest(const AddFreedraw &ink) { return part(ink, std::max<qsizetype>(0, ink.points.size() - 2), 2); }
AddShape latest(const AddShape &shape) { return shape; }
AddFrame latest(const AddFrame &frame) { return frame; }
// What is held moves as a whole, once a frame.
std::monostate latest(const Grab &) { return {}; }
std::monostate latest(const Write &) { return {}; }
std::monostate latest(const Place &) { return {}; }
Erase latest(const Erase &erase) {
    return {erase.path.mid(std::max<qsizetype>(0, erase.path.size() - 2)), erase.radius};
}
SelectInside latest(const SelectInside &select) {
    return {select.loop.mid(std::max<qsizetype>(0, select.loop.size() - 2))};
}

QRectF bounds(std::monostate) { return {}; }
QRectF bounds(const Write &) { return {}; }
QRectF bounds(const Place &) { return {}; }
QRectF bounds(const Erase &erase) {
    return QPolygonF(erase.path).boundingRect().adjusted(-erase.radius, -erase.radius, erase.radius, erase.radius);
}
QRectF bounds(const SelectInside &select) { return QPolygonF(select.loop).boundingRect(); }
QRectF bounds(const Scene &scene) {
    QRectF all;
    for (const Element &element : scene.elements)
        all |= paintedBounds(element);
    return all;
}
QRectF bounds(const Edit &edit) { return bounds(added(edit)); }
QRectF bounds(const Grab &grab) { return grab.isMoved() ? bounds(grab.now.scene) : QRectF(); }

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

struct Guides {
    QTransform toItem;
    qreal unit;
    QColor trail, line, handle;
    Pictures pictures;
};

void paintPath(QPainter &painter, const QList<QPointF> &path, const QPen &pen) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(pen);
    if (path.size() == 1) painter.drawPoint(path.first());
    else painter.drawPolyline(path);
}

void paint(QPainter &, std::monostate, const Guides &) {}
void paint(QPainter &, const Write &, const Guides &) {}
void paint(QPainter &, const Place &, const Guides &) {}
void paint(QPainter &painter, const AddFreedraw &ink, const Guides &guides) {
    const QRectF clip = guides.toItem.inverted().mapRect(painter.clipBoundingRect());
    // The runs meet, so they fade together.
    AddFreedraw opaque = ink;
    opaque.style.opacity = 100;
    const Scene shown = painter.hasClipping() ? near(opaque, clip) : added(opaque);
    paintSheet(painter, guides.toItem.mapRect(bounds(shown)), ink.style.opacity / 100.,
               [&](QPainter &on) { paintScene(on, shown, guides.toItem); });
}
void paint(QPainter &painter, const Edit &edit, const Guides &guides) {
    paintScene(painter, added(edit), guides.toItem);
}
void paint(QPainter &painter, const Erase &erase, const Guides &guides) {
    const qreal width = 2 * erase.radius * guides.toItem.m11();
    paintPath(painter, guides.toItem.map(QPolygonF(erase.path)),
              QPen(guides.trail, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
}
void paint(QPainter &painter, const SelectInside &select, const Guides &guides) {
    paintPath(painter, guides.toItem.map(QPolygonF(select.loop)), QPen(guides.line, guides.unit));
}
void paint(QPainter &painter, const Grab &grab, const Guides &guides) {
    if (grab.isMoved()) paintScene(painter, grab.now.scene, guides.toItem, guides.pictures);
}

void paintFrame(QPainter &painter, const QRectF &frame, const std::optional<QPointF> &knob, const Guides &guides) {
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(guides.line, std::max(1., std::round(guides.unit))));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(frame);
    painter.setBrush(guides.handle);
    const QPointF half = QPointF(handleSize, handleSize) * guides.unit / 2;
    for (const Qt::Corner corner : corners)
        painter.drawRect(QRectF(cornerOf(frame, corner) - half, cornerOf(frame, corner) + half));
    painter.setRenderHint(QPainter::Antialiasing);
    if (knob) painter.drawEllipse(*knob, half.x(), half.y());
}

} // namespace

void SceneCanvas::setStore(SceneStore *store) {
    if (m_store == store) return;
    if (m_store) disconnect(m_store, nullptr, this, nullptr);
    m_store = store;
    if (store) connect(store, &SceneStore::changed, this, &SceneCanvas::settle);
    emit changed();
    settle();
}

Scene SceneCanvas::scene() const {
    if (!m_store) return {};
    Scene scene = m_store->scene();
    const auto *grab = std::get_if<Grab>(&m_gesture);
    if (!grab || !grab->isMoved()) return scene;
    ElementIds held;
    for (const Element &element : grab->held.scene.elements)
        held.insert(element.id());
    scene.elements.removeIf([&](const Element &element) { return held.count(element.id()) > 0; });
    return scene;
}

Gesture SceneCanvas::begin(QPointF at, qreal pressure) {
    switch (m_tool) {
    case Tool::Select: return beginSelect(at);
    case Tool::Pen: return AddFreedraw{{at}, {pressure}, m_style};
    case Tool::Eraser: return Erase{{at}, tapRadius * m_unit / m_view->zoom()};
    case Tool::Rectangle: return AddShape{Shape::Rectangle, at, at, m_style};
    case Tool::Ellipse: return AddShape{Shape::Ellipse, at, at, m_style};
    case Tool::Diamond: return AddShape{Shape::Diamond, at, at, m_style};
    case Tool::Line: return AddShape{Shape::Line, at, at, m_style};
    case Tool::Arrow: return AddShape{Shape::Arrow, at, at, m_style, tapRadius * m_unit / m_view->zoom()};
    case Tool::Text: return Write{at};
    case Tool::Frame: return AddFrame{at, at, m_style.opacity};
    case Tool::Hand: break;
    case Tool::Image: return Place{at};
    }
    return {};
}

Gesture SceneCanvas::beginSelect(QPointF at) {
    const qreal reach = tapRadius * m_unit / m_view->zoom();
    const auto grab = [&](const Grip &grip) { return Grab{at, at, grip, held(m_store->state()), {}, reach}; };
    if (m_store->hasSelection()) {
        const QPointF position = m_view->toItem().map(at);
        const QRectF frame = this->frame(m_box);
        const std::optional<QPointF> knob = this->knob();
        if (knob && QLineF(position, *knob).length() <= 2 * handleSize * m_unit) return grab(Knob{});
        const qreal x = frame.width() / 4, y = frame.height() / 4;
        // A small selection can still be moved by its middle.
        const bool isMiddle = frame.adjusted(x, y, -x, -y).contains(position);
        for (const Qt::Corner corner : corners)
            if (!isMiddle && QLineF(position, cornerOf(frame, corner)).length() <= 2 * handleSize * m_unit)
                return grab(corner);
        if (frame.contains(position)) return grab(Middle{});
    }
    const Select select{at, reach};
    const SceneState picked = reduce(m_store->state(), {select, 0, 0});
    // A tap adds to the selection and a drag replaces it.
    if (!picked.selection.empty()) return Grab{at, at, {}, held(picked), {}, reach};
    m_store->dispatch(select);
    return SelectInside{{at}};
}

void SceneCanvas::addSample(QPointF position, qreal pressure) {
    const QPointF at = m_view->toScene(position);
    const QRectF before = latestBounds(m_gesture);
    if (std::holds_alternative<std::monostate>(m_gesture)) m_gesture = begin(at, pressure);
    else std::visit([&](auto &gesture) { extend(gesture, at, pressure, slip() / m_view->zoom()); }, m_gesture);
    repaint(before | latestBounds(m_gesture));
    polish();
}

void SceneCanvas::updatePolish() {
    auto *grab = std::get_if<Grab>(&m_gesture);
    if (!grab || !grab->isMoved()) return;
    const QRectF before = bounds(*grab);
    grab->now = reduce(grab->held, {edit(*grab), 0, 0});
    repaint(before | bounds(*grab));
    settle();
}

void SceneCanvas::finish() {
    const Gesture done = drop();
    if (const auto *grab = std::get_if<Grab>(&done)) {
        const Select select{grab->from, tapRadius * m_unit / m_view->zoom()};
        if (grab->isMoved()) {
            // A shape dragged from outside the selection moves alone.
            if (grab->held.selection != m_store->state().selection) m_store->dispatch(select);
            m_store->dispatch(edit(*grab));
        } else if (std::holds_alternative<Middle>(grab->grip)) tap(select);
    } else if (const auto *write = std::get_if<Write>(&done)) {
        TextTarget target = textAt(m_store->scene(), write->at, tapRadius * m_unit / m_view->zoom());
        // Excalidraw centres the first line on the pointer.
        const qreal line = m_style.fontSize * lineHeightOf(m_style.fontFamily);
        if (target.box.isNull()) target.box = QRectF(write->at - QPointF(0, line / 2), QSizeF(0, line));
        emit textChosen(target);
    } else if (const auto *place = std::get_if<Place>(&done)) emit imageWanted(place->at);
    else
        std::visit(
            [&](const auto &gesture) {
                if constexpr (std::is_constructible_v<Edit, decltype(gesture)>) m_store->dispatch(gesture);
            },
            done);
    settle();
}

void SceneCanvas::tap(const Select &select) {
    const SceneState &state = m_store->state();
    const ElementIds picked = reduce(state, {select, 0, 0}).selection;
    if (picked.empty()) m_store->dispatch(select);
    else if (picked != state.selection) m_store->dispatch(ToggleSelect{select.point, select.radius});
    // A second tap on the only one selected keeps it.
    else if (const TextTarget target = textAt(state.scene, select.point, select.radius); picked.count(target.textId))
        emit textChosen(target);
}

void SceneCanvas::cancel() {
    drop();
    settle();
}

Gesture SceneCanvas::drop() {
    const Gesture dropped = std::exchange(m_gesture, {});
    repaint(std::visit([](const auto &gesture) { return bounds(gesture); }, dropped));
    return dropped;
}

void SceneCanvas::settle() {
    emit sceneChanged();
    const auto *grab = std::get_if<Grab>(&m_gesture);
    const bool isMoved = grab && grab->isMoved();
    const SceneState state = isMoved ? grab->now : m_store ? m_store->state() : SceneState();
    // As in Excalidraw, no frame shows while the selection turns.
    const bool isTurning = isMoved && std::holds_alternative<Knob>(grab->grip);
    const QRectF box = isTurning ? QRectF() : state.selectionBounds();
    const bool canTurn = state.pivot().has_value();
    if ((box == m_box && canTurn == m_canTurn) || !m_view) return;
    const qreal reach = handleSize * m_unit, far = reach + knobGap * m_unit;
    for (const QRectF &each : {m_box, box})
        if (!each.isNull()) update(frame(each).adjusted(-reach, -far, reach, far).toAlignedRect());
    m_box = box;
    m_canTurn = canTurn;
}

QRectF SceneCanvas::frame(const QRectF &box) const {
    const qreal gap = handleSize * m_unit / 2;
    return m_view->toItem().mapRect(box).adjusted(-gap, -gap, gap, gap);
}

std::optional<QPointF> SceneCanvas::knob() const {
    if (m_box.isNull() || !m_canTurn) return std::nullopt;
    const QRectF frame = this->frame(m_box);
    const qreal gap = knobGap * m_unit, above = frame.top() - gap;
    return QPointF(frame.center().x(), above > handleSize * m_unit ? above : frame.bottom() + gap);
}

void SceneCanvas::repaint(const QRectF &area) {
    if (!area.isNull()) update(m_view->toItem().mapRect(area).toAlignedRect().adjusted(-1, -1, 1, 1));
}

void SceneCanvas::paint(QPainter *painter) {
    const Guides guides{m_view->toItem(), m_unit, m_trailColor, m_guideColor, m_handleColor, m_view->pictures()};
    std::visit([&](const auto &gesture) { excalidraw::paint(*painter, gesture, guides); }, m_gesture);
    if (!m_box.isNull()) paintFrame(*painter, frame(m_box), knob(), guides);
}

} // namespace excalidraw

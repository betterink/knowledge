#include "SceneCanvas.h"
#include "SceneCrop.h"
#include "SceneGeometry.h"
#include "ScenePainter.h"
#include <QtCore/QHash>
#include <QtCore/QLineF>
#include <QtCore/QRandomGenerator>
#include <QtCore/QtMath>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QStyleHints>
#include <algorithm>
#include <climits>
#include <cmath>
#include <utility>

namespace excalidraw {
namespace {

// What an edit adds, as the store would add it.
Scene added(const Edit &edit) { return reduce({}, {edit, 0, 0}).scene; }

// In dp: the radius of a tap and the eraser, and the size of a handle.
constexpr qreal tapRadius = 10, handleSize = 10;
// In dp: how far from a handle the pen holds it.
constexpr qreal handleReach = 2 * handleSize;
// In dp, as in Excalidraw: how far a shape snaps, and how large a guide marks its points and gaps.
constexpr qreal snapReach = 8, snapMark = 4, gapMark = 8;
// In dp: the size of a link's mark, how far out of a corner it lies and how far a tap reaches.
constexpr qreal linkSize = 14, linkGap = 12, linkReach = 16;
// In dp: how far beside lines the pen picks colours.
constexpr qreal pickReach = 5;
// In dp, from the frame to the middle of the knob.
constexpr qreal knobGap = 30;
// In dp, as Excalidraw outlines a shape: beside it, and how wide.
constexpr qreal outlineGap = 4, outlineWidth = 10;
constexpr Qt::Corner corners[] = {Qt::TopLeftCorner, Qt::TopRightCorner, Qt::BottomLeftCorner, Qt::BottomRightCorner};
constexpr Qt::Edges cropEdges[] = {Qt::LeftEdge,
                                   Qt::RightEdge,
                                   Qt::TopEdge,
                                   Qt::BottomEdge,
                                   Qt::LeftEdge | Qt::TopEdge,
                                   Qt::RightEdge | Qt::TopEdge,
                                   Qt::LeftEdge | Qt::BottomEdge,
                                   Qt::RightEdge | Qt::BottomEdge};

bool isElbow(const std::optional<Element> &line) { return line && line->isElbowed(); }

// Holds the selection and the arrows that follow it.
Grab grabbed(const SceneState &state, QPointF at, const Grip &grip, qreal reach) {
    const QList<Element> &elements = state.scene.elements;
    SceneState free = state;
    // A grid would swallow this move.
    free.scene.rest = {};
    const QList<Element> moved = reduce(free, {MoveSelection{1, 1}, 0, 0}).scene.elements;
    const auto isHeld = [&](qsizetype i) {
        return moved[i] != elements[i] || state.selection.count(elements[i].id()) > 0;
    };
    ElementIds ends;
    for (qsizetype i = 0; i < elements.size(); ++i)
        for (const bool isStart : {true, false})
            if (isHeld(i) && elements[i].isElbowed()) ends.insert(elements[i].boundTo(isStart));
    // The end of an elbow arrow may bind to any shape.
    const bool isEnd = isElbow(state.line()) && std::holds_alternative<LinePoint>(grip);
    Grab grab{at, at, grip, {{{}, state.scene.rest}, {}, {}, state.selection, state.point, state.cropping},
              {}, {}, reach};
    for (qsizetype i = 0; i < elements.size(); ++i) {
        // Frames take in what moves into them.
        const bool isFrame = elements[i].type() == ElementType::Frame;
        if (!isHeld(i) && !isEnd && !isFrame && !ends.count(elements[i].id())) continue;
        grab.held.scene.elements.append(elements[i]);
        if (!isHeld(i)) grab.still.insert(elements[i].id());
    }
    return grab;
}

// Leaves out what is held but stays.
SceneState moving(const Grab &grab, SceneState state) {
    state.scene.elements.removeIf([&](const Element &element) { return grab.still.count(element.id()) > 0; });
    return state;
}

// What a grab lines up as it goes on; only a level frame snaps by its corner.
Snapping snappingFor(const Grab &grab, const Scene &scene, const QRectF &shown, qreal reach) {
    const auto *corner = std::get_if<Qt::Corner>(&grab.grip);
    const SelectionFrame frame = grab.held.selectionFrame();
    if (corner ? frame.angle != 0 : !std::holds_alternative<Middle>(grab.grip)) return {};
    const Snapping whole = snappingOf(scene, moving(grab, grab.held), shown, reach);
    return corner ? Snapping{{cornerOf(frame.box, *corner)}, whole.still, reach} : whole;
}

// What is in line as the grab shows now.
Alignment alignedNow(const Grab &grab) {
    if (!std::holds_alternative<Qt::Corner>(grab.grip)) return align(grab.snapping, grab.to - grab.from);
    return alignedAt(grab.now.selectionFrame().box, grab.snapping.still);
}

Edit edit(const Grab &grab, Middle) {
    const QPointF by = grab.to - grab.from, to = by + align(grab.snapping, by).shift;
    return MoveSelection{to.x(), to.y(), grab.reach};
}

Edit edit(const Grab &grab, Qt::Corner corner) {
    const auto [box, angle] = grab.held.selectionFrame();
    const QPointF pulled = grab.to - grab.from;
    // Along the sides of the frame.
    const QPointF by = QTransform().rotateRadians(-angle).map(pulled + align(grab.snapping, pulled).shift);
    const auto anchor = Qt::Corner(Qt::BottomRightCorner - corner);
    const QPointF sides = cornerOf(box, corner) - cornerOf(box, anchor);
    return ResizeSelection{anchor, clampedScale(sides.x(), 1 + by.x() / sides.x()),
                           clampedScale(sides.y(), 1 + by.y() / sides.y()), grab.reach};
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

Edit edit(const Grab &grab, LinePoint point) {
    const Element line = grab.held.line().value_or(Element{});
    const QPointF from =
        point.isNew ? line.middleBefore(point.index) : line.rotation().map(line.points().value(point.index));
    return MovePoint{point.index, from + grab.to - grab.from, point.isNew, grab.reach};
}

Edit edit(const Grab &grab, ElbowPart part) {
    const Element line = grab.held.line().value_or(Element{});
    return MovePart{part.index, line.middleBefore(part.index) + grab.to - grab.from};
}

Edit edit(const Grab &grab, CropEdges crop) { return CropImage{crop.edges, grab.to - grab.from}; }

Edit edit(const Grab &grab) {
    return std::visit([&](auto grip) { return edit(grab, grip); }, grab.grip);
}

// The shape that a gesture would add, or nothing.
std::optional<Element> drawnShape(const SceneState &state, const Gesture &gesture) {
    const auto *shape = std::get_if<AddShape>(&gesture);
    if (!shape) return std::nullopt;
    const QList<Element> elements = reduce(state, {*shape, 0, 0}).scene.elements;
    return elements.size() > state.scene.elements.size() ? std::optional(elements.last()) : std::nullopt;
}

QList<Element> framesIn(const Scene &scene) {
    QList<Element> frames;
    std::copy_if(scene.elements.begin(), scene.elements.end(), std::back_inserter(frames),
                 [](const Element &element) { return element.type() == ElementType::Frame && !element.isDeleted(); });
    return frames;
}

// From 0 to 1; what is in no frame keeps all of its paint.
qreal opacityOf(const QList<Element> &frames, const QString &id) {
    const auto frame = std::find_if(frames.begin(), frames.end(), [&](const Element &each) { return each.id() == id; });
    return frame == frames.end() ? 1 : frame->opacity();
}

// As faint as it shows in frames that are not painted with it.
Scene faded(Scene scene, QList<Element> frames) {
    ElementIds own;
    for (const Element &element : std::as_const(scene.elements))
        own.insert(element.id());
    frames.removeIf([&](const Element &frame) { return own.count(frame.id()) > 0; });
    for (Element &element : scene.elements)
        if (const qreal opacity = opacityOf(frames, element.frameId()); opacity < 1)
            element.json["opacity"] = 100 * element.opacity() * opacity;
    return scene;
}

// How faint the frame that would take in new ink makes it.
qreal opacityAround(const QList<Element> &frames, const AddFreedraw &ink) {
    // Only its extent decides, however many points it has.
    const QRectF box = QPolygonF(ink.points).boundingRect();
    return opacityOf(frames, frameAround(frames, added(AddFreedraw{{box.topLeft(), box.bottomRight()}, {}}).elements));
}

// The shape an arrow's dragged end would bind to, or empty.
QString targetOf(const SceneState &state, const Gesture &gesture) {
    const auto *grab = std::get_if<Grab>(&gesture);
    const auto *point = grab && grab->isMoved() ? std::get_if<LinePoint>(&grab->grip) : nullptr;
    if (!point || point->isNew) return {};
    const Element arrow = reduce(state, {edit(*grab), 0, 0}).line().value_or(Element{});
    if (point->index == 0) return arrow.boundTo(true);
    const bool isLast = point->index == grab->held.line().value_or(Element{}).points().size() - 1;
    return isLast ? arrow.boundTo(false) : QString();
}

// A shape's outline once its sides lie this much further out.
QPainterPath around(Element shape, qreal by) {
    const QRectF box = shape.box();
    const bool isDiamond = shape.type() == ElementType::Diamond;
    const qreal side = std::hypot(box.width(), box.height());
    // The corners of a diamond move further than its sides.
    const qreal x = isDiamond ? by * side / box.height() : by, y = isDiamond ? by * side / box.width() : by;
    shape.setBox(box.adjusted(-x, -y, x, y));
    return shape.outline();
}

// Excalidraw binds lines and arrows instead.
bool linesUp(const Gesture &gesture) {
    const auto *shape = std::get_if<AddShape>(&gesture);
    return shape ? shape->shape != Shape::Line && shape->shape != Shape::Arrow
                 : std::holds_alternative<AddFrame>(gesture);
}

template <class Box> Box linedUp(Box box, const Beside &beside) {
    if (box.from == box.to) return box;
    box.from += beside.shift;
    box.to += beside.shift;
    box.to += align({{box.to}, beside.still, beside.reach}, {}).shift;
    return box;
}

// A new shape where it shows and is stored.
Gesture placed(const SceneState &state, const Gesture &gesture, const Beside &beside) {
    if (const auto *shape = std::get_if<AddShape>(&gesture))
        return std::get<AddShape>(snapped(state, linedUp(*shape, beside)));
    if (const auto *frame = std::get_if<AddFrame>(&gesture))
        return std::get<AddFrame>(snapped(state, linedUp(*frame, beside)));
    return gesture;
}

// What is in line with a new shape.
Alignment alignedNow(const Gesture &gesture, const Beside &beside) {
    if (const auto *shape = std::get_if<AddShape>(&gesture))
        return alignedAt(QRectF(shape->from, shape->to).normalized(), beside.still);
    if (const auto *frame = std::get_if<AddFrame>(&gesture))
        return alignedAt(QRectF(frame->from, frame->to).normalized(), beside.still);
    return {};
}

// How far a tap may slip, in item pixels.
qreal slip() { return QGuiApplication::styleHints()->startDragDistance(); }

// Where the select tool tapped, unless on a handle.
std::optional<QPointF> tapOf(const Gesture &done, qreal slip) {
    if (const auto *grab = std::get_if<Grab>(&done))
        return grab->isMoved() || !std::holds_alternative<Middle>(grab->grip) ? std::nullopt
                                                                              : std::optional(grab->from);
    const auto *select = std::get_if<SelectInside>(&done);
    if (!select) return std::nullopt;
    const QSizeF size = QPolygonF(select->loop).boundingRect().size();
    return std::hypot(size.width(), size.height()) <= slip ? std::optional(select->loop.first()) : std::nullopt;
}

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
void extend(Pick &pick, QPointF at, qreal, qreal) { pick.at = at; }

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
std::monostate latest(const Pick &) { return {}; }
Erase latest(const Erase &erase) {
    return {erase.path.mid(std::max<qsizetype>(0, erase.path.size() - 2)), erase.radius};
}
SelectInside latest(const SelectInside &select) {
    return {select.loop.mid(std::max<qsizetype>(0, select.loop.size() - 2))};
}

QRectF bounds(std::monostate) { return {}; }
QRectF bounds(const Write &) { return {}; }
QRectF bounds(const Place &) { return {}; }
QRectF bounds(const Pick &) { return {}; }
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
QRectF bounds(const Alignment &aligned, qreal reach) {
    QRectF all;
    const auto cover = [&](const QPolygonF &guide) {
        all |= guide.boundingRect().adjusted(-reach, -reach, reach, reach);
    };
    for (const QList<QPointF> &guide : aligned.guides)
        cover(guide);
    for (const QLineF &gap : aligned.gaps)
        cover({gap.p1(), gap.p2()});
    return all;
}
QRectF bounds(const Grab &grab) {
    return grab.isMoved() ? bounds(grab.now.scene) | bounds(grab.aligned, grab.reach) : QRectF();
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

struct Guides {
    QTransform toItem;
    qreal unit;
    QColor trail, line, handle;
    Pictures pictures;
    // Around what is painted, and how faint theirs makes new ink.
    QList<Element> frames;
    qreal inkOpacity;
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
void paint(QPainter &, const Pick &, const Guides &) {}
void paint(QPainter &painter, const AddFreedraw &ink, const Guides &guides) {
    const QRectF clip = guides.toItem.inverted().mapRect(painter.clipBoundingRect());
    // The runs meet, so they fade together.
    AddFreedraw opaque = ink;
    opaque.style.opacity = 100;
    Scene shown = painter.hasClipping() ? near(opaque, clip) : added(opaque);
    // Runs of a see-through colour would darken where they cross.
    if (shown.elements.size() > 1 && shown.elements.first().strokeColor().alpha() < 255) shown = added(opaque);
    paintSheet(painter, guides.toItem.mapRect(bounds(shown)), guides.inkOpacity * ink.style.opacity / 100.,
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

bool isBetweenPoints(const Grip &grip) {
    const auto *point = std::get_if<LinePoint>(&grip);
    return std::holds_alternative<ElbowPart>(grip) || (point && point->isNew);
}

// These crowd out the inside of a small selection.
bool isOnFrame(const Grip &grip) {
    return std::holds_alternative<Qt::Corner>(grip) || std::holds_alternative<CropEdges>(grip);
}

QPen hairline(const Guides &guides) { return {guides.line, std::max(1., std::round(guides.unit))}; }

// As in Excalidraw, with a bar at each end and two shorter ones in the middle.
void paintGap(QPainter &painter, const QLineF &gap, qreal reach) {
    const QPointF bar = gap.dx() == 0 ? QPointF(reach, 0) : QPointF(0, reach);
    const QPointF beside = QPointF(bar.y(), bar.x()) / 4;
    painter.drawLine(gap);
    for (const QPointF end : {gap.p1(), gap.p2()})
        painter.drawLine(end - bar, end + bar);
    for (const QPointF middle : {gap.center() - beside, gap.center() + beside})
        painter.drawLine(middle - bar / 2, middle + bar / 2);
}

void paint(QPainter &painter, const Alignment &aligned, const Guides &guides) {
    painter.setPen(hairline(guides));
    const qreal arm = snapMark * guides.unit / 2;
    for (const QLineF &gap : aligned.gaps)
        paintGap(painter, guides.toItem.map(gap), gapMark * guides.unit);
    for (const QList<QPointF> &guide : aligned.guides) {
        const QPolygonF points = guides.toItem.map(QPolygonF(guide));
        painter.drawLine(points.first(), points.last());
        for (const QPointF at : points) {
            painter.drawLine(at - QPointF(arm, arm), at + QPointF(arm, arm));
            painter.drawLine(at - QPointF(arm, -arm), at + QPointF(arm, -arm));
        }
    }
}

void paint(QPainter &painter, const Grab &grab, const Guides &guides) {
    if (!grab.isMoved()) return;
    paintScene(painter, faded(grab.now.scene, guides.frames), guides.toItem, guides.pictures);
    paint(painter, grab.aligned, guides);
}

void paintFrame(QPainter &painter, const QRectF &frame, const QTransform &turned, const Guides &guides) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, !turned.isIdentity());
    painter.setPen(hairline(guides));
    painter.setBrush(Qt::NoBrush);
    painter.setTransform(turned, true);
    painter.drawRect(frame);
    painter.restore();
}

// Marks the sides too, as a pen has no cursor.
void paintCropMarks(QPainter &painter, const QRectF &frame, const QTransform &turned, const Guides &guides) {
    const qreal reach = std::min(12 * guides.unit, std::min(frame.width(), frame.height()) / 6);
    QPainterPath marks;
    marks.setFillRule(Qt::WindingFill);
    for (const Qt::Edges edges : cropEdges)
        marks.addRect(QRectF(placeOf(frame, edges) - QPointF(reach, reach), QSizeF(2 * reach, 2 * reach)));
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, !turned.isIdentity());
    painter.setTransform(turned, true);
    painter.setClipPath(marks, Qt::IntersectClip);
    painter.setBrush(Qt::NoBrush);
    // The light rim shows on dark pictures.
    for (const auto &[colour, width] : {std::pair(guides.handle, 6), {guides.line, 4}}) {
        painter.setPen(QPen(colour, width * guides.unit, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.drawRect(frame);
    }
    painter.restore();
}

// What a crop leaves out shows faintly around the image.
void paintCutOff(QPainter &painter, Element whole, const QPolygonF &shown, const Guides &guides) {
    // Stronger than Excalidraw's 10 percent, for e-ink.
    whole.json["opacity"] = whole.opacity() * 30;
    QPainterPath around;
    around.addRect(guides.toItem.mapRect(paintedBounds(whole)));
    QPainterPath inside;
    inside.addPolygon(shown);
    painter.save();
    painter.setClipPath(around - inside, Qt::IntersectClip);
    paintScene(painter, {{whole}, {}}, guides.toItem, guides.pictures);
    painter.restore();
}

void paintOutline(QPainter &painter, const Element &shape, const Guides &guides) {
    const qreal width = outlineWidth * guides.unit, middle = outlineGap * guides.unit + width / 2;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.strokePath(guides.toItem.map(around(shape, middle / guides.toItem.m11())), QPen(guides.trail, width));
}

void paintLock(QPainter &painter, QPointF at, const Guides &guides) {
    QPainterPath shackle({-3, 0});
    shackle.arcTo(QRectF(-3, -6, 6, 6), 180, -180);
    shackle.lineTo(3, 0);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(at);
    painter.scale(guides.unit, guides.unit);
    painter.setPen(QPen(guides.line, 1.5));
    painter.setBrush(guides.handle);
    painter.drawPath(shackle);
    painter.drawRect(QRectF(-5, -1, 10, 8));
    painter.restore();
}

// The upper right corners of what is locked, but for labels.
QList<QPointF> lockedCorners(const Scene &scene) {
    QList<QPointF> corners;
    for (const Element &element : scene.visible())
        if (element.isLocked() && element.type() != ElementType::Unknown && element.containerId().isEmpty())
            corners.append(element.rotation().map(element.box().topRight()));
    return corners;
}

// As in Excalidraw, beside the upper right corner, in item coordinates.
QPointF linkMark(const Element &element, const QTransform &toItem, qreal unit) {
    const QPointF out = QTransform().rotateRadians(element.angle()).map(QPointF(linkGap, -linkGap) * unit);
    return toItem.map(element.rotation().map(element.box().topRight())) + out;
}

// Excalidraw's arrow out of a box, on its grid of 24 units.
void paintLink(QPainter &painter, QPointF at, const Guides &guides) {
    const qreal scale = linkSize * guides.unit / 24;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(at);
    painter.scale(scale, scale);
    painter.translate(-12, -12);
    painter.fillRect(QRectF(0, 0, 24, 24), guides.handle);
    painter.setPen(QPen(guides.line, 2.5));
    painter.drawPolyline(QPolygonF{{18, 13}, {18, 21}, {3, 21}, {3, 6}, {11, 6}});
    painter.drawPolyline(QPolygonF{{15, 3}, {21, 3}, {21, 9}});
    painter.drawLine(10, 14, 21, 3);
    painter.restore();
}

// What shows the mark of its link.
QList<Element> linkedIn(const Scene &scene, const ElementIds &selection) {
    QList<Element> linked = scene.visible();
    linked.removeIf([&](const Element &element) {
        return element.link().isEmpty() || element.type() == ElementType::Unknown || selection.count(element.id());
    });
    return linked;
}

void paintHandle(QPainter &painter, const Handle &handle, const Guides &guides) {
    const bool isCorner = std::holds_alternative<Qt::Corner>(handle.grip);
    const qreal half = handleSize * guides.unit / (isBetweenPoints(handle.grip) ? 4 : 2);
    painter.setRenderHint(QPainter::Antialiasing, !isCorner);
    painter.setPen(hairline(guides));
    painter.setBrush(handle.isFilled ? guides.line : guides.handle);
    const QRectF box(handle.at - QPointF(half, half), handle.at + QPointF(half, half));
    isCorner ? painter.drawRect(box) : painter.drawEllipse(box);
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
        if (!grab->still.count(element.id())) held.insert(element.id());
    scene.elements.removeIf([&](const Element &element) { return held.count(element.id()) > 0; });
    return scene;
}

QStringList SceneCanvas::styleKeys() const {
    static const QHash<Tool, ElementType> drawn{
        {Tool::Pen, ElementType::Freedraw},    {Tool::Rectangle, ElementType::Rectangle},
        {Tool::Ellipse, ElementType::Ellipse}, {Tool::Diamond, ElementType::Diamond},
        {Tool::Line, ElementType::Line},       {Tool::Arrow, ElementType::Arrow},
        {Tool::Text, ElementType::Text},       {Tool::Frame, ElementType::Frame}};
    return styleKeysOf(drawn.value(m_tool, ElementType::Unknown));
}

Gesture SceneCanvas::begin(QPointF at, qreal pressure) {
    if (m_picksColor) return Pick{at};
    m_link = linkAt(at);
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
    const auto grab = [&](const Grip &grip) { return grabbed(m_store->state(), at, grip, reach); };
    if (m_store->hasSelection()) {
        const QPointF position = m_view->toItem().map(at);
        const QRectF frame = this->frame(m_frame.box);
        const QPointF inFrame = turned(m_frame).inverted().map(position);
        const qreal x = frame.width() / 4, y = frame.height() / 4;
        // A small selection can still be moved by its middle.
        const bool isMiddle = frame.adjusted(x, y, -x, -y).contains(inFrame);
        std::optional<Grip> nearest;
        qreal distance = handleReach * m_unit;
        for (const Handle &handle : handles()) {
            const qreal away = QLineF(position, handle.at).length();
            if (away > distance || (isMiddle && isOnFrame(handle.grip))) continue;
            nearest = handle.grip;
            distance = away;
        }
        if (nearest) return grab(*nearest);
        if (hasFrame() && frame.contains(inFrame)) return grab(m_whole ? Grip(CropEdges{}) : Middle{});
    }
    const Select select{at, reach};
    const SceneState picked = reduce(m_store->state(), {select, 0, 0});
    // A tap adds to the selection and a drag replaces it.
    if (!picked.selection.empty()) return grabbed(picked, at, Middle{}, reach);
    m_store->dispatch(select);
    return SelectInside{{at}};
}

void SceneCanvas::addSample(QPointF position, qreal pressure) {
    const QPointF at = m_view->toScene(position);
    const QRectF before = latestBounds(placed(m_store->state(), m_gesture, m_beside));
    if (std::holds_alternative<std::monostate>(m_gesture)) {
        m_gesture = begin(at, pressure);
        // The stored shape keeps the strokes that the pen showed.
        if (auto *shape = std::get_if<AddShape>(&m_gesture)) shape->seed = QRandomGenerator::global()->bounded(INT_MAX);
        const QRectF shown = m_view->toItem().inverted().mapRect(boundingRect());
        const qreal reach = snapReach * m_unit / m_view->zoom();
        if (auto *grab = std::get_if<Grab>(&m_gesture); grab && m_snapsToObjects)
            grab->snapping = snappingFor(*grab, m_store->scene(), shown, reach);
        m_beside = m_snapsToObjects && linesUp(m_gesture) ? besideOf(m_store->scene(), at, shown, reach) : Beside();
    } else std::visit([&](auto &gesture) { extend(gesture, at, pressure, slip() / m_view->zoom()); }, m_gesture);
    repaint(before | latestBounds(placed(m_store->state(), m_gesture, m_beside)));
    polish();
}

void SceneCanvas::updatePolish() {
    aim();
    auto *grab = std::get_if<Grab>(&m_gesture);
    if (!grab || !grab->isMoved()) return;
    const QRectF before = bounds(*grab);
    grab->now = moving(*grab, reduce(grab->held, {edit(*grab), 0, 0}));
    grab->aligned = alignedNow(*grab);
    repaint(before | bounds(*grab));
    settle();
}

void SceneCanvas::finish() {
    const Gesture done = drop();
    const std::optional<QPointF> tapped = tapOf(done, slip() / m_view->zoom());
    if (tapped && !m_link.isEmpty()) emit linkChosen(m_link, m_view->toItem().map(*tapped));
    else if (const auto *grab = std::get_if<Grab>(&done)) {
        const Select select{grab->from, tapRadius * m_unit / m_view->zoom()};
        if (grab->isMoved()) {
            // A shape dragged from outside the selection moves alone.
            if (grab->held.selection != m_store->state().selection) m_store->dispatch(select);
            m_store->dispatch(edit(*grab));
        } else if (const auto *point = std::get_if<LinePoint>(&grab->grip); point && !point->isNew)
            m_store->dispatch(SelectPoint{point->index});
        else if (const auto *part = std::get_if<ElbowPart>(&grab->grip); part && part->isFixed)
            m_store->dispatch(FreePart{part->index});
        else if (std::holds_alternative<Middle>(grab->grip) || isBetweenPoints(grab->grip)) tap(select);
    } else if (const auto *write = std::get_if<Write>(&done)) {
        TextTarget target = textAt(m_store->scene(), write->at, tapRadius * m_unit / m_view->zoom());
        // Excalidraw centres the first line on the pointer.
        const qreal line = m_style.fontSize * lineHeightOf(m_style.fontFamily);
        if (target.box.isNull()) target.box = QRectF(write->at - QPointF(0, line / 2), QSizeF(0, line));
        emit textChosen(target);
    } else if (const auto *place = std::get_if<Place>(&done)) emit imageWanted(place->at);
    else if (const auto *pick = std::get_if<Pick>(&done))
        emit colorPicked(
            colorAt(m_store->scene(), pick->at, pickReach * m_unit / m_view->zoom(), m_view->pictures()).name());
    else if (const QString locked = tappedLock(done); !locked.isEmpty())
        emit lockedChosen(locked, m_view->toItem().map(std::get<SelectInside>(done).loop.first()));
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
    else m_store->dispatch(select);
}

QString SceneCanvas::tappedLock(const Gesture &done) const {
    const std::optional<QPointF> tap = tapOf(done, slip() / m_view->zoom());
    if (!tap || !std::holds_alternative<SelectInside>(done)) return {};
    return m_store->state().lockedAt(*tap, tapRadius * m_unit / m_view->zoom());
}

QString SceneCanvas::linkAt(QPointF at) const {
    const QTransform toItem = m_view->toItem();
    QString link;
    // The last one lies on top.
    for (const Element &element : m_linked)
        if (QLineF(toItem.map(at), linkMark(element, toItem, m_unit)).length() <= linkReach * m_unit)
            link = element.link();
    return link;
}

void SceneCanvas::cancel() {
    drop();
    settle();
}

Gesture SceneCanvas::drop() {
    Gesture dropped = std::exchange(m_gesture, {});
    if (m_store) {
        dropped = placed(m_store->state(), dropped, m_beside);
        repaint(std::visit([](const auto &gesture) { return bounds(gesture); }, dropped));
    }
    aim();
    return dropped;
}

void SceneCanvas::aim() {
    const SceneState state = m_store ? m_store->state() : SceneState();
    const Gesture gesture = placed(state, m_gesture, m_beside);
    const std::optional<Element> before = std::exchange(m_drawn, drawnShape(state, gesture));
    for (const std::optional<Element> &each : {before, m_drawn})
        if (each) repaint(paintedBounds(*each));
    const Alignment were = std::exchange(m_aligned, alignedNow(gesture, m_beside));
    for (const Alignment &each : {were, m_aligned})
        repaint(bounds(each, tapRadius * m_unit / m_view->zoom()));
    const auto *ink = std::get_if<AddFreedraw>(&gesture);
    const qreal opacity = ink ? opacityAround(m_frames, *ink) : 1;
    if (std::exchange(m_inkOpacity, opacity) != opacity && ink) repaint(bounds(*ink));
    const QString id = m_drawn ? m_drawn->boundTo(false) : targetOf(state, gesture);
    std::optional<Element> target;
    if (!id.isEmpty())
        for (const Element &element : state.scene.elements)
            if (element.id() == id) target = element;
    if (target == m_target) return;
    for (const std::optional<Element> &each : {m_target, target})
        if (each) repaint(around(*each, (outlineGap + outlineWidth) * m_unit / m_view->zoom()).boundingRect());
    m_target = target;
}

void SceneCanvas::settle() {
    emit sceneChanged();
    const auto *grab = std::get_if<Grab>(&m_gesture);
    const bool isMoved = grab && grab->isMoved();
    const SceneState state = isMoved ? grab->now : m_store ? m_store->state() : SceneState();
    m_frames = m_store ? framesIn(m_store->scene()) : QList<Element>();
    if (const QList<QPointF> locks = m_store ? lockedCorners(m_store->scene()) : QList<QPointF>(); locks != m_locks) {
        m_locks = locks;
        update();
    }
    if (const QList<Element> linked = linkedIn(scene(), state.selection); linked != m_linked) {
        m_linked = linked;
        update();
    }
    // As in Excalidraw, no frame shows while the selection turns.
    const bool isTurning = isMoved && std::holds_alternative<Knob>(grab->grip);
    const SelectionFrame frame = isTurning ? SelectionFrame() : state.selectionFrame();
    const bool canTurn = !state.cropping && state.pivot().has_value();
    const std::optional<Element> line = isTurning ? std::nullopt : state.line();
    uncover(state);
    const bool isSame = frame.box == m_frame.box && frame.angle == m_frame.angle;
    if ((isSame && canTurn == m_canTurn && line == m_line && state.point == m_point) || !m_view) return;
    const qreal reach = handleReach * m_unit, far = reach + knobGap * m_unit;
    for (const SelectionFrame &each : {m_frame, frame}) {
        if (each.box.isNull()) continue;
        const QRectF held = this->frame(each.box).adjusted(-reach, -far, reach, far);
        update(turned(each).mapRect(held).toAlignedRect());
    }
    m_frame = frame;
    m_canTurn = canTurn;
    m_line = line;
    m_point = state.point;
}

void SceneCanvas::uncover(const SceneState &state) {
    std::optional<Element> whole;
    if (state.cropping) whole = uncropped(state.image().value_or(Element{}), state.cropping->original);
    if (whole == m_whole || !m_view) return;
    for (const std::optional<Element> &each : {m_whole, whole})
        if (each) repaint(paintedBounds(*each));
    m_whole = whole;
}

QRectF SceneCanvas::frame(const QRectF &box) const {
    // As in Excalidraw, a line's points keep clear of the corners.
    const qreal gap = m_whole ? 0 : handleSize * m_unit * (m_line ? 1.5 : 0.5);
    return m_view->toItem().mapRect(box).adjusted(-gap, -gap, gap, gap);
}

QTransform SceneCanvas::turned(const SelectionFrame &around) const {
    return turnAbout(frame(around.box).center(), around.angle);
}

bool SceneCanvas::hasFrame() const {
    return !m_frame.box.isNull() && (!m_line || (m_line->points().size() > 2 && !isElbow(m_line)));
}

QPointF SceneCanvas::knob() const {
    const QRectF frame = this->frame(m_frame.box);
    const qreal gap = knobGap * m_unit, margin = handleSize * m_unit, middle = frame.center().x();
    const QPointF above = turned(m_frame).map(QPointF(middle, frame.top() - gap));
    const bool hasRoom = boundingRect().adjusted(margin, margin, -margin, -margin).contains(above);
    return hasRoom ? above : turned(m_frame).map(QPointF(middle, frame.bottom() + gap));
}

QList<Handle> SceneCanvas::handles() const {
    QList<Handle> handles;
    if (m_whole) {
        for (const Qt::Edges edges : cropEdges)
            handles.append({CropEdges{edges}, turned(m_frame).map(placeOf(frame(m_frame.box), edges))});
        return handles;
    }
    for (const Qt::Corner corner : corners)
        if (hasFrame()) handles.append({corner, turned(m_frame).map(cornerOf(frame(m_frame.box), corner))});
    if (hasFrame() && m_canTurn) handles.append({Knob{}, knob()});
    if (!m_line) return handles;
    const QTransform toItem = m_view->toItem();
    const QPolygonF points = (m_line->rotation() * toItem).map(QPolygonF(m_line->points()));
    const bool isElbow = excalidraw::isElbow(m_line);
    const std::set<qsizetype> fixed = m_line->fixedParts();
    // Leaves room to hold the line itself, or the ends beside a part.
    const qreal shortest = (isElbow ? 2 : 6) * handleReach * m_unit;
    for (qsizetype i = 1; i < points.size(); ++i)
        if (QLineF(points[i - 1], points[i]).length() >= shortest)
            handles.append({isElbow ? Grip(ElbowPart{i, fixed.count(i) > 0}) : LinePoint{i, true},
                            toItem.map(m_line->middleBefore(i)), fixed.count(i) > 0});
    // Of two in one place, the last is held.
    for (qsizetype i = 0; i < points.size(); i += isElbow ? points.size() - 1 : 1)
        handles.append({LinePoint{i, false}, points[i], m_point && points[i] == points[*m_point]});
    return handles;
}

void SceneCanvas::repaint(const QRectF &area) {
    if (!area.isNull()) update(m_view->toItem().mapRect(area).toAlignedRect().adjusted(-1, -1, 1, 1));
}

void SceneCanvas::paint(QPainter *painter) {
    const Guides guides{m_view->toItem(),   m_unit,   m_trailColor, m_guideColor, m_handleColor,
                        m_view->pictures(), m_frames, m_inkOpacity};
    if (m_target) paintOutline(*painter, *m_target, guides);
    if (m_whole) paintCutOff(*painter, *m_whole, turned(m_frame).map(QPolygonF(frame(m_frame.box))), guides);
    if (m_drawn) paintScene(*painter, faded({{*m_drawn}, {}}, m_frames), guides.toItem);
    else if (m_store)
        std::visit([&](const auto &gesture) { excalidraw::paint(*painter, gesture, guides); },
                   placed(m_store->state(), m_gesture, m_beside));
    excalidraw::paint(*painter, m_aligned, guides);
    for (const QPointF at : m_tool == Tool::Select ? m_locks : QList<QPointF>())
        paintLock(*painter, guides.toItem.map(at), guides);
    for (const Element &element : std::as_const(m_linked))
        paintLink(*painter, linkMark(element, guides.toItem, m_unit), guides);
    if (hasFrame()) paintFrame(*painter, frame(m_frame.box), turned(m_frame), guides);
    if (m_whole) return paintCropMarks(*painter, frame(m_frame.box), turned(m_frame), guides);
    for (const Handle &handle : handles())
        paintHandle(*painter, handle, guides);
}

} // namespace excalidraw

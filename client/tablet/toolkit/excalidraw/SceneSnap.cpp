#include "SceneSnap.h"
#include "SceneGeometry.h"
#include <QtCore/QHash>
#include <QtCore/QMap>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace excalidraw {
namespace {

// Halves go up, as in Excalidraw.
QPointF onGrid(QPointF at, qreal size) {
    return {std::floor(at.x() / size + 0.5) * size, std::floor(at.y() / size + 0.5) * size};
}

template <class Other> Other snap(const SceneState &, const Other &edit, qreal) { return edit; }

AddShape snap(const SceneState &, AddShape shape, qreal size) {
    shape.from = onGrid(shape.from, size);
    shape.to = onGrid(shape.to, size);
    return shape;
}

AddFrame snap(const SceneState &, AddFrame frame, qreal size) {
    frame.from = onGrid(frame.from, size);
    frame.to = onGrid(frame.to, size);
    return frame;
}

AddImage snap(const SceneState &, AddImage image, qreal size) {
    image.center = onGrid(image.center, size);
    return image;
}

MovePoint snap(const SceneState &, MovePoint move, qreal size) {
    move.to = onGrid(move.to, size);
    return move;
}

MovePart snap(const SceneState &, MovePart move, qreal size) {
    move.to = onGrid(move.to, size);
    return move;
}

MoveSelection snap(const SceneState &state, MoveSelection move, qreal size) {
    const QList<Element> visible = state.scene.visible();
    const QPointF corner = boundsOf(among(visible, withFrameContents(visible, state.selection))).topLeft();
    const QPointF by = onGrid(corner + QPointF(move.dx, move.dy), size) - corner;
    move.dx = by.x();
    move.dy = by.y();
    return move;
}

Paste snap(const SceneState &, Paste paste, qreal size) {
    const Scene copied{paste.elements, {}};
    const QPointF fromMiddle = boundsOf(copied.visible()).topLeft() - copied.bounds().center();
    paste.middle = onGrid(paste.middle + fromMiddle, size) - fromMiddle;
    return paste;
}

ResizeSelection snap(const SceneState &state, ResizeSelection resize, qreal size) {
    const auto [box, angle] = state.selectionFrame();
    const QPointF anchor = cornerOf(box, resize.anchor);
    const QPointF side = cornerOf(box, Qt::Corner(Qt::BottomRightCorner - resize.anchor)) - anchor;
    const QTransform turned = turnAbout(box.center(), angle);
    const QPointF pulled = turned.map(anchor + QPointF(side.x() * resize.scaleX, side.y() * resize.scaleY));
    const QPointF to = turned.inverted().map(onGrid(pulled, size)) - anchor;
    resize.scaleX = clampedScale(side.x(), to.x() / side.x());
    resize.scaleY = clampedScale(side.y(), to.y() / side.y());
    return resize;
}

// As in Excalidraw, the picture behind the edges moves freely.
CropImage snap(const SceneState &state, CropImage crop, qreal size) {
    const std::optional<Element> image = state.image();
    if (!image || !crop.edges) return crop;
    const QPointF pulled = image->rotation().map(placeOf(image->box(), crop.edges));
    crop.by = onGrid(pulled + crop.by, size) - pulled;
    return crop;
}

// As in Excalidraw, a diamond or an ellipse on its own has no corners.
QList<QPointF> pointsOf(const QList<Element> &together) {
    const bool isAlone = together.size() == 1;
    const QRectF box = isAlone ? together.first().box() : boundsOf(together);
    const QPointF centre = box.center();
    QPolygonF points{box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft(), centre};
    if (!isAlone) return points;
    const Element &only = together.first();
    if (only.type() == ElementType::Diamond || only.type() == ElementType::Ellipse)
        points = {{centre.x(), box.top()},
                  {box.right(), centre.y()},
                  {centre.x(), box.bottom()},
                  {box.left(), centre.y()},
                  centre};
    return only.rotation().map(points);
}

using Coordinate = qreal (*)(QPointF);
qreal xOf(QPointF at) { return at.x(); }
qreal yOf(QPointF at) { return at.y(); }

QRectF swapped(const QRectF &box) { return {box.y(), box.x(), box.height(), box.width()}; }

QList<Gap> gapsBetween(const QList<QRectF> &boxes) {
    QList<Gap> gaps;
    for (const QRectF &one : boxes)
        for (const QRectF &next : boxes) {
            const QPointF from(one.right(), std::max(one.top(), next.top()));
            const QPointF to(next.left(), std::min(one.bottom(), next.bottom()));
            if (from.x() < to.x() && from.y() <= to.y()) gaps.append({{from, to}, one.left(), next.right()});
        }
    return gaps;
}

// Where a box makes two gaps even.
struct Place {
    // How far it lies from there.
    qreal shift;
    // Where the two start and end once it is there.
    std::pair<qreal, qreal> one, other;
};

// In the middle of a gap, or as far away on either side.
std::array<Place, 3> placesAt(const Gap &gap, const QRectF &box) {
    const qreal from = gap.space.left(), to = gap.space.right(), width = gap.space.width();
    const bool isBeside = box.top() <= gap.space.bottom() && box.bottom() >= gap.space.top();
    const auto when = [](bool fits, qreal shift) { return fits ? shift : std::numeric_limits<qreal>::infinity(); };
    return {{{when(isBeside && width > box.width(), (from + to) / 2 - box.center().x()),
              {from, box.left()},
              {box.right(), to}},
             {when(isBeside, gap.last + width - box.left()), {from, to}, {gap.last, box.left()}},
             {when(isBeside, gap.first - width - box.right()), {box.right(), gap.first}, {from, to}}}};
}

QList<QLineF> evenGaps(const QList<Gap> &gaps, const QRectF &box) {
    QList<QLineF> even;
    for (const Gap &gap : gaps)
        for (const Place &place : placesAt(gap, box)) {
            if (std::abs(place.shift) > 1e-6) continue;
            const qreal y = (std::max(box.top(), gap.space.top()) + std::min(box.bottom(), gap.space.bottom())) / 2;
            for (const auto &[from, to] : {place.one, place.other})
                even.append({from, y, to, y});
        }
    return even;
}

qreal nearestShift(const Snapping &snapping, QPointF by, Coordinate along, const QList<Gap> &gaps, const QRectF &box) {
    std::optional<qreal> nearest;
    const auto consider = [&](qreal shift) {
        if (std::abs(shift) <= snapping.reach && (!nearest || std::abs(shift) < std::abs(*nearest))) nearest = shift;
    };
    for (const QPointF from : snapping.moved)
        for (const QPointF to : snapping.still)
            consider(along(to) - along(from + by));
    for (const Gap &gap : gaps)
        for (const Place &place : placesAt(gap, box))
            consider(place.shift);
    return nearest.value_or(0);
}

// The lines that points share with those that stay, sorted along each.
QList<QList<QPointF>> guidesThrough(const QList<QPointF> &moved, const QList<QPointF> &still, Coordinate at,
                                    Coordinate along) {
    QMap<qint64, QList<QPointF>> lines, guides;
    const auto key = [&](QPointF point) { return qRound64(at(point) * 1e6); };
    for (const QPointF point : moved)
        lines[key(point)].append(point);
    for (const QPointF point : still)
        if (const auto line = lines.constFind(key(point)); line != lines.constEnd()) guides[key(point)].append(point);
    for (auto guide = guides.begin(); guide != guides.end(); ++guide) {
        *guide += lines[guide.key()];
        std::sort(guide->begin(), guide->end(), [&](QPointF a, QPointF b) { return along(a) < along(b); });
    }
    return guides.values();
}

// What shows, without what changes and its labels.
QList<Element> staying(const Scene &scene, const QList<Element> &changing, const QRectF &shown) {
    ElementIds ids;
    for (const Element &element : changing)
        ids.insert(element.id());
    QList<Element> elements = scene.visible();
    elements.removeIf([&](const Element &element) {
        if (ids.count(element.id()) || ids.count(element.containerId()) || element.type() == ElementType::Unknown)
            return true;
        // Level lines have no height, and such rectangles meet nothing.
        return !shown.intersects(element.bounds().adjusted(-0.5, -0.5, 0.5, 0.5));
    });
    return elements;
}

// Groups are one, and so are shapes with their labels.
QList<QList<Element>> together(const QList<Element> &elements) {
    QHash<QString, QList<Element>> all;
    for (const Element &element : elements) {
        const QString container = element.containerId(), group = element.groupId();
        all[!group.isEmpty() ? group : !container.isEmpty() ? container : element.id()].append(element);
    }
    return all.values();
}

} // namespace

Snapping snappingOf(const Scene &scene, const SceneState &held, const QRectF &shown, qreal reach) {
    QList<Element> moved = among(scene.visible(), held.selection);
    moved.removeIf([](const Element &element) { return !element.containerId().isEmpty(); });
    if (moved.isEmpty()) return {};
    Snapping snapping{pointsOf(moved), {}, reach, boundsOf(moved)};
    QList<QRectF> boxes, turned;
    for (const QList<Element> &one : together(staying(scene, held.scene.elements, shown))) {
        snapping.still += pointsOf(one);
        boxes.append(boundsOf(one));
        turned.append(swapped(boxes.last()));
    }
    snapping.across = gapsBetween(boxes);
    snapping.down = gapsBetween(turned);
    return snapping;
}

Beside besideOf(const Scene &scene, QPointF start, const QRectF &shown, qreal reach) {
    const QList<Element> elements = staying(scene, {}, shown);
    QList<QPointF> apart, still;
    // As in Excalidraw, a start lines up with single members.
    for (const Element &element : elements)
        apart += pointsOf({element});
    for (const QList<Element> &one : together(elements))
        still += pointsOf(one);
    return {align({{start}, apart, reach}, {}).shift, still, reach};
}

Alignment align(const Snapping &snapping, QPointF by) {
    QRectF box = snapping.box.translated(by);
    const QPointF shift(nearestShift(snapping, by, xOf, snapping.across, box),
                        nearestShift(snapping, by, yOf, snapping.down, swapped(box)));
    box.translate(shift);
    QList<QPointF> moved = snapping.moved;
    for (QPointF &point : moved)
        point += by + shift;
    QList<QLineF> gaps = evenGaps(snapping.across, box);
    for (const QLineF &gap : evenGaps(snapping.down, swapped(box)))
        gaps.append({gap.y1(), gap.x1(), gap.y2(), gap.x2()});
    return {shift, guidesThrough(moved, snapping.still, xOf, yOf) + guidesThrough(moved, snapping.still, yOf, xOf),
            gaps};
}

Alignment alignedAt(const QRectF &box, const QList<QPointF> &still) {
    return align({{box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()}, still}, {});
}

Edit snapped(const SceneState &state, const Edit &edit) {
    const std::optional<Grid> grid = state.scene.grid();
    if (!grid) return edit;
    return std::visit([&](const auto &each) -> Edit { return snap(state, each, grid->size); }, edit);
}

} // namespace excalidraw

#include "SceneBinding.h"
#include "SceneGeometry.h"
#include <QtCore/QJsonArray>
#include <algorithm>
#include <cmath>
#include <limits>

namespace excalidraw {
namespace {

// Excalidraw's own distances.
qreal largestGap(const Element &shape) {
    const QSizeF size = shape.box().size();
    const qreal side = std::min(size.width(), size.height()) * (shape.type() == ElementType::Diamond ? M_SQRT1_2 : 1);
    return std::clamp(side / 4, 16., 32.);
}

bool canBind(const Element &element) {
    static const std::set<ElementType> types{ElementType::Rectangle, ElementType::Ellipse, ElementType::Diamond,
                                             ElementType::Image,     ElementType::Text,    ElementType::Frame};
    return types.count(element.type()) && element.isEditable() && element.containerId().isEmpty();
}

// How far past a shape's centre an arrow aims, as a share of the way to its corners.
qreal focusOf(const Element &shape, QPointF from, QPointF end) {
    const QRectF box = shape.box();
    const QPointF centre = box.center();
    const QTransform upright = shape.rotation().inverted();
    // Makes axes of the lines between opposite corners.
    QTransform toAxes =
        QTransform::fromTranslate(-centre.x(), -centre.y()) * QTransform::fromScale(2 / box.width(), 2 / box.height());
    if (shape.type() != ElementType::Diamond) toAxes *= QTransform(0.5, 0.5, 0.5, -0.5, 0, 0);
    const QPointF at = toAxes.map(upright.map(end)), step = at - toAxes.map(upright.map(from));
    constexpr qreal none = std::numeric_limits<qreal>::infinity();
    // Where the arrow, drawn on, meets an axis.
    const auto meet = [](qreal across, qreal stepAcross, qreal along, qreal stepAlong) {
        const qreal steps = -across / stepAcross, share = std::abs(along + steps * stepAlong);
        // Excalidraw's lines reach three times as far as the corners.
        return steps >= 0 && share <= 3 ? share : none;
    };
    const qreal share = std::min(meet(at.x(), step.x(), at.y(), step.y()), meet(at.y(), step.y(), at.x(), step.x()));
    if (share == none) return 0;
    const QPointF line = end - from, toEnd = end - centre;
    return line.x() * toEnd.y() > toEnd.x() * line.y() ? -share : share;
}

} // namespace

bool isOn(const Element &shape, QPointF point, qreal reach) {
    const bool isSolid =
        shape.isFilled() && shape.fillStyle() == FillStyle::Solid && shape.type() != ElementType::Frame;
    return distanceTo(shape, point) <= std::max(largestGap(shape), reach + 4)
           || (isSolid && shape.outline().contains(point));
}

std::optional<Element> bindableAt(const QList<Element> &visible, QPointF end, qreal reach) {
    const auto top = std::find_if(visible.rbegin(), visible.rend(), [&](const Element &element) {
        return canBind(element) && isOn(element, end, reach);
    });
    return top == visible.rend() ? std::nullopt : std::optional(*top);
}

std::optional<Element> elbowBindableAt(const QList<Element> &visible, QPointF end, qreal reach) {
    std::optional<Element> smallest = bindableAt(visible, end, reach);
    if (smallest) return smallest;
    const auto size = [](const Element &shape) { return shape.box().width() * shape.box().height(); };
    for (const Element &shape : visible)
        if (canBind(shape) && shape.type() != ElementType::Frame && shape.outline().contains(end)
            && (!smallest || size(shape) <= size(*smallest)))
            smallest = shape;
    return smallest;
}

QJsonObject bindingTo(const Element &shape, QPointF from, QPointF end) {
    const qreal gap = distanceTo(shape, end);
    // Excalidraw keeps an end that lies deeper inside this far away.
    return {{"elementId", shape.id()},
            {"focus", focusOf(shape, from, end)},
            {"gap", gap > largestGap(shape) ? 14 : std::max(1., gap)}};
}

QJsonObject elbowBindingTo(const Element &shape, QPointF end) {
    const QRectF box = shape.box();
    const ElementType type = shape.type();
    QPointF by = shape.rotation().inverted().map(end) - box.center();
    // From the centre at 0 to the sides at 1, and to the outline.
    const qreal x = 2 * std::abs(by.x()) / box.width(), y = 2 * std::abs(by.y()) / box.height();
    const bool isRound = type == ElementType::Ellipse, isDiamond = type == ElementType::Diamond;
    const qreal out = isRound ? std::hypot(x, y) : isDiamond ? x + y : std::max(x, y);
    const bool isLevel = x > y;
    const qreal length = isLevel ? box.width() : box.height(), breadth = isLevel ? box.height() : box.width();
    qreal &ahead = isLevel ? by.rx() : by.ry(), &beside = isLevel ? by.ry() : by.rx();
    // Ends deep inside, or near the middle of a side, go to the middle.
    if (out < 0.9 || std::abs(beside) < std::clamp(breadth / 20, 5., 80.))
        by = isLevel ? QPointF(std::copysign(length / 2, ahead), 0) : QPointF(0, std::copysign(length / 2, ahead));
    else by /= out;
    constexpr qreal gap = 5;
    by += gap * by / std::hypot(by.x(), by.y());
    if (!isRound && !isDiamond) beside = std::clamp(beside, -breadth / 2, breadth / 2);
    // Excalidraw keeps off the exact middle, where the nearest side is unclear.
    const auto share = [](qreal by, qreal side) { return by == 0 ? 0.5001 : 0.5 + by / side; };
    return {{"elementId", shape.id()},
            {"focus", 0},
            {"gap", 0},
            {"fixedPoint", QJsonArray{share(by.x(), box.width()), share(by.y(), box.height())}}};
}

QPointF boundPoint(const Element &shape, const QJsonValue &elbowBinding) {
    const QJsonValue share = elbowBinding["fixedPoint"];
    const QRectF box = shape.box();
    return shape.rotation().map(box.topLeft()
                                + QPointF(share[0].toDouble() * box.width(), share[1].toDouble() * box.height()));
}

} // namespace excalidraw

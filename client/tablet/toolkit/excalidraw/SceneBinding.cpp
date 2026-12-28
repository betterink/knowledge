#include "SceneBinding.h"
#include "SceneGeometry.h"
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

QJsonObject bindingTo(const Element &shape, QPointF from, QPointF end) {
    const qreal gap = distanceTo(shape, end);
    // Excalidraw keeps an end that lies deeper inside this far away.
    return {{"elementId", shape.id()},
            {"focus", focusOf(shape, from, end)},
            {"gap", gap > largestGap(shape) ? 14 : std::max(1., gap)}};
}

} // namespace excalidraw

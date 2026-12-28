#include "SceneCrop.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace excalidraw {
namespace {

// The least that Excalidraw leaves of a side.
constexpr qreal leastSide = 10;

// Takes the picture's pixels to their place before turning.
QTransform placement(const Element &image, QSizeF original) {
    const QRectF part = shownPart(image, original), box = image.box();
    const QJsonValue flip = image.json["scale"];
    return QTransform::fromTranslate(box.center().x(), box.center().y())
        .scale(flip[0].toDouble(1) * box.width() / part.width(), flip[1].toDouble(1) * box.height() / part.height())
        .translate(-part.center().x(), -part.center().y());
}

QJsonValue toJson(const QRectF &part, QSizeF original) {
    const auto isWhole = [](qreal side, qreal all) { return std::abs(side - all) < 1e-4; };
    if (isWhole(part.width(), original.width()) && isWhole(part.height(), original.height())) return QJsonValue::Null;
    return QJsonObject{{"x", part.x()},
                       {"y", part.y()},
                       {"width", part.width()},
                       {"height", part.height()},
                       {"naturalWidth", original.width()},
                       {"naturalHeight", original.height()}};
}

} // namespace

QRectF shownPart(const Element &image, QSizeF size) {
    const QJsonValue crop = image.json["crop"];
    if (!crop.isObject()) return {{}, size};
    // Crops count the original's pixels.
    const auto scale = [](qreal size, const QJsonValue &original) {
        return size / std::max(1., original.toDouble(size));
    };
    return QTransform::fromScale(scale(size.width(), crop["naturalWidth"]), scale(size.height(), crop["naturalHeight"]))
        .mapRect(
            QRectF(crop["x"].toDouble(), crop["y"].toDouble(), crop["width"].toDouble(), crop["height"].toDouble()));
}

QSizeF originalSize(const Element &image, const Pictures &pictures) {
    const QJsonValue crop = image.json["crop"];
    if (!crop.isObject()) return pictures.sizes.value(image.fileId());
    return {crop["naturalWidth"].toDouble(), crop["naturalHeight"].toDouble()};
}

Element uncropped(const Element &image, QSizeF original) {
    QRectF box = placement(image, original).mapRect(QRectF({}, original));
    // It turns about its own centre.
    box.moveCenter(image.rotation().map(box.center()));
    Element whole = image;
    whole.json["x"] = box.x();
    whole.json["y"] = box.y();
    whole.json["width"] = box.width();
    whole.json["height"] = box.height();
    whole.json["crop"] = QJsonValue::Null;
    return whole;
}

Crop cropped(const Element &image, QSizeF original, Qt::Edges edges, QPointF by) {
    const QTransform place = placement(image, original);
    const QRectF all({}, original), whole = place.mapRect(all), box = image.box();
    const QPointF along = QTransform().rotateRadians(-image.angle()).map(by);
    QRectF next = box, shown = box;
    // Nothing shows beyond the picture, however small it is.
    if (edges & Qt::LeftEdge)
        next.setLeft(std::max(std::min(box.left() + along.x(), box.right() - leastSide), whole.left()));
    if (edges & Qt::RightEdge)
        next.setRight(std::min(std::max(box.right() + along.x(), box.left() + leastSide), whole.right()));
    if (edges & Qt::TopEdge)
        next.setTop(std::max(std::min(box.top() + along.y(), box.bottom() - leastSide), whole.top()));
    if (edges & Qt::BottomEdge)
        next.setBottom(std::min(std::max(box.bottom() + along.y(), box.top() + leastSide), whole.bottom()));
    if (edges) shown = next;
    else
        shown.translate(-std::max(std::min(along.x(), box.left() - whole.left()), box.right() - whole.right()),
                        -std::max(std::min(along.y(), box.top() - whole.top()), box.bottom() - whole.bottom()));
    // A mirrored picture ends where its image begins.
    const auto shift = [](qreal scale, qreal first, qreal last) {
        return scale < 0 ? std::pair(last / scale, first / scale) : std::pair(first / scale, last / scale);
    };
    const auto [left, right] = shift(place.m11(), shown.left() - box.left(), shown.right() - box.right());
    const auto [top, bottom] = shift(place.m22(), shown.top() - box.top(), shown.bottom() - box.bottom());
    return {next, toJson(shownPart(image, original).adjusted(left, top, right, bottom) & all, original)};
}

} // namespace excalidraw

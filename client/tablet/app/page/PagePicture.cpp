#include "PagePicture.h"
#include "InlineLayout.h"
#include <QtCore/QBuffer>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtQuick/QQuickPaintedItem>
#include <QtQuick/private/qquickrectangle_p.h>
#include <algorithm>
#include <cmath>

namespace {

// rect in whole pixels, where the screen puts it.
QRectF snapped(const QPainter &painter, const QRectF &rect) {
    const QTransform &toPixels = painter.transform();
    const QRectF pixels = toPixels.mapRect(rect);
    const QPointF corner(std::round(pixels.left()), std::round(pixels.top()));
    const QPointF end(std::round(pixels.right()), std::round(pixels.bottom()));
    return toPixels.inverted().mapRect(QRectF(corner, end));
}

void drawRectangle(QPainter &painter, QQuickRectangle &item, const QRectF &rect) {
    const QQuickPen &pen = *item.border();
    const qreal width = pen.isValid() ? pen.width() : 0;
    const qreal radius = item.radius(), inset = std::max(0.0, radius - width);
    const QRectF outer = radius > 0 ? rect : snapped(painter, rect);
    const QRectF inner = outer.adjusted(width, width, -width, -width);
    QPainterPath fill, border;
    fill.addRoundedRect(inner, inset, inset);
    border.addRoundedRect(outer, radius, radius);
    border.addRoundedRect(inner, inset, inset);
    painter.fillPath(fill, item.color());
    if (width > 0) painter.fillPath(border, pen.color());
}

void drawText(QPainter &painter, const QQuickItem &item, const QRectF &rect) {
    painter.setFont(item.property("font").value<QFont>());
    painter.setPen(item.property("color").value<QColor>());
    const bool wraps = item.property("wrapMode").toInt() != 0;
    const int flags = item.property("horizontalAlignment").toInt() | item.property("verticalAlignment").toInt()
                      | (wraps ? Qt::TextWordWrap : Qt::TextSingleLine);
    painter.drawText(rect.adjusted(item.property("leftPadding").toReal(), item.property("topPadding").toReal(),
                                   -item.property("rightPadding").toReal(), -item.property("bottomPadding").toReal()),
                     flags, item.property("text").toString());
}

// Icons carry their own SVG; other images stay blank.
void drawIcon(QPainter &painter, const QQuickItem &item, const QRectF &rect) {
    const QByteArray source = item.property("source").toUrl().toEncoded();
    if (!source.startsWith("data:")) return;
    QByteArray svg = QByteArray::fromPercentEncoding(source.mid(source.indexOf(',') + 1));
    QBuffer buffer(&svg);
    QImageReader reader(&buffer, "svg");
    const QRectF place = snapped(painter, rect);
    reader.setScaledSize(painter.transform().mapRect(place).size().toSize());
    painter.drawImage(place, reader.read());
}

void drawPainted(QPainter &painter, QQuickPaintedItem &item, const QRectF &rect) {
    painter.save();
    painter.setClipRect(rect, Qt::IntersectClip);
    painter.fillRect(rect, item.fillColor());
    item.paint(&painter);
    painter.restore();
}

void draw(QPainter &painter, QQuickItem &item) {
    const QRectF rect({}, item.size());
    QList<QQuickItem *> children = item.childItems();
    std::stable_sort(children.begin(), children.end(),
                     [](const QQuickItem *a, const QQuickItem *b) { return a->z() < b->z(); });
    const auto above =
        std::find_if(children.begin(), children.end(), [](const QQuickItem *child) { return child->z() >= 0; });
    const auto drawChild = [&painter](QQuickItem *child) {
        if (!child->isVisible()) return;
        painter.save();
        painter.translate(child->position());
        painter.setOpacity(painter.opacity() * child->opacity());
        draw(painter, *child);
        painter.restore();
    };
    if (item.clip()) painter.setClipRect(rect, Qt::IntersectClip);
    std::for_each(children.begin(), above, drawChild);
    if (const auto *label = qobject_cast<const InlineLayout *>(&item)) label->draw(&painter);
    else if (auto *painted = qobject_cast<QQuickPaintedItem *>(&item)) drawPainted(painter, *painted, rect);
    else if (auto *box = qobject_cast<QQuickRectangle *>(&item)) drawRectangle(painter, *box, rect);
    else if (item.inherits("QQuickText")) drawText(painter, item, rect);
    else if (item.inherits("QQuickImage")) drawIcon(painter, item, rect);
    std::for_each(above, children.end(), drawChild);
}

} // namespace

QImage pagePicture(QQuickItem *view, qreal pixelsPerUnit) {
    QImage image((view->size() * pixelsPerUnit).toSize(), QImage::Format_RGB32);
    if (image.isNull()) return image;
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(pixelsPerUnit, pixelsPerUnit);
    draw(painter, *view);
    return image;
}

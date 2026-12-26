#include "InkCrops.h"
#include <QtCore/QBuffer>
#include <QtGui/QPainter>
#include <algorithm>

namespace {

// Page shown around ink and its candidates, in dp.
constexpr qreal cropMargin = 80;

qreal penWidth(const geometry::InkPoint &from, const geometry::InkPoint &to) {
    return 2 + (from.pressure + to.pressure) * 2.5;
}

// What the group's ink covers, pen width included.
QRectF inkBounds(const DrawnGroup &group) {
    const geometry::InkPoint pressed{{}, 1};
    const qreal reach = penWidth(pressed, pressed) / 2 * group.unit;
    QRectF bounds;
    for (const DrawnStroke &stroke : group.strokes)
        for (const auto &path : stroke.paths)
            for (const geometry::InkPoint &point : path)
                bounds |= QRectF(point.at, QSizeF()).adjusted(-reach, -reach, reach, reach);
    return bounds;
}

// Content the crops show; none when page hides some of the ink.
std::optional<QRectF> cropRegion(const DrawnGroup &group, const PageImage &page) {
    const QRectF ink = inkBounds(group);
    const QRectF shown(page.offset, page.image.size().toSizeF() / page.pixelsPerUnit);
    if ((ink.top() < shown.top() && !page.atTop) || (ink.bottom() > shown.bottom() && !page.atBottom))
        return std::nullopt;
    QRectF region = ink;
    for (const api::TargetCandidate &candidate : group.candidates)
        for (const api::ContentRect &rect : candidate.bounds)
            region |= QRectF(rect.x, rect.y, rect.width, rect.height);
    const qreal margin = cropMargin * group.unit;
    return (region.adjusted(-margin, -margin, margin, margin) & shown) | ink;
}

// Whether the renderer returned no page; even an empty note has a margin rule.
bool isBlank(const QImage &image) {
    if (image.isNull()) return true;
    const QImage pixels = image.convertToFormat(QImage::Format_ARGB32);
    const QRgb first = pixels.pixel(0, 0);
    for (int y = 0; y < pixels.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        if (std::any_of(line, line + pixels.width(), [first](QRgb pixel) { return pixel != first; })) return false;
    }
    return true;
}

api::PngImage toPng(const QImage &image) {
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return {QString::fromLatin1(png.toBase64())};
}

std::vector<api::PenSample> toSamples(const DrawnStroke &stroke) {
    std::vector<api::PenSample> samples;
    for (const auto &path : stroke.paths)
        for (const geometry::InkPoint &point : path)
            samples.push_back({point.at.x(), point.at.y(), qRound64(point.elapsedMs), point.pressure});
    return samples;
}

} // namespace

void drawPath(QPainter *painter, const QList<geometry::InkPoint> &points, const QColor &color, qreal scale,
              bool lasso) {
    for (qsizetype i = 0; i < points.size(); ++i) {
        const geometry::InkPoint &point = points[i];
        const geometry::InkPoint &previous = points[std::max<qsizetype>(0, i - 1)];
        const qreal width = scale * (lasso ? 1 : penWidth(previous, point));
        painter->setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->drawLine(previous.at, point.at + QPointF(i == 0 ? 0.01 : 0, 0));
    }
}

std::optional<api::InkGroup> inkGroup(const DrawnGroup &group, const PageImage &page) {
    if (isBlank(page.image)) return std::nullopt;
    const std::optional<QRectF> region = cropRegion(group, page);
    if (!region) return std::nullopt;
    const qreal scale = page.pixelsPerUnit;
    // Whole pixels, so both crops have the region's exact size.
    const QRect pixels = QRectF((region->topLeft() - page.offset) * scale, region->size() * scale).toAlignedRect();
    const QPointF origin = page.offset + QPointF(pixels.topLeft()) / scale;

    QImage pageCrop(pixels.size(), QImage::Format_RGB32);
    pageCrop.fill(Qt::white);
    QImage inkCrop = pageCrop;
    QImage view = page.image;
    view.setDevicePixelRatio(1);
    QPainter(&pageCrop).drawImage(-pixels.topLeft(), view);
    QPainter painter(&inkCrop);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.translate(-origin);
    std::vector<api::Stroke> strokes;
    for (const DrawnStroke &stroke : group.strokes) {
        for (const auto &path : stroke.paths)
            drawPath(&painter, path, group.color, group.unit, false);
        strokes.push_back({stroke.id, toSamples(stroke)});
    }
    painter.end();
    const api::ContentRect frame{origin.x(), origin.y(), pixels.width() / scale, pixels.height() / scale};
    const api::PngImage ink = toPng(inkCrop), print = toPng(pageCrop);
    if (ink.pngBase64.isEmpty() || print.pngBase64.isEmpty()) return std::nullopt;
    return api::InkGroup{group.id, 0, group.candidates, strokes, {frame, scale, ink, print}};
}

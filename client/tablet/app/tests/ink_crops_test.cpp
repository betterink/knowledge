#include "InkCrops.h"
#include "TestSupport.h"
#include <QtGui/QPainter>
#include <cmath>

namespace {

// A dot printed on the page, in content coordinates.
const QPointF printed(40, 130);

// A view of 300 x 200 units at offset, showing the printed dot.
PageImage pageAt(QPointF offset, qreal scale = 2, bool atTop = false, bool atBottom = false) {
    QImage image((QSizeF(300, 200) * scale).toSize(), QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.scale(scale, scale);
    painter.translate(-offset);
    painter.fillRect(QRectF(printed - QPointF(2, 2), QSizeF(4, 4)), Qt::black);
    painter.end();
    // As a grab returns it on a dense screen.
    image.setDevicePixelRatio(scale);
    return {image, offset, scale, atTop, atBottom};
}

DrawnGroup groupOf(const QList<QList<QPointF>> &paths) {
    DrawnStroke stroke{"s1", {}};
    for (const auto &points : paths) {
        stroke.paths.emplaceBack();
        for (const QPointF at : points)
            stroke.paths.last().append({at, 0.5, 100.0 * double(stroke.paths.size()) + at.x()});
    }
    return {"g1", {stroke}, {}, Qt::black, 1};
}

// Whether a content point is dark on a crop.
bool dark(const api::CaptureFrame &frame, const api::PngImage &crop, QPointF at) {
    const QImage image = QImage::fromData(QByteArray::fromBase64(crop.pngBase64.toLatin1()), "PNG");
    const QPointF pixel = (at - QPointF(frame.region.x, frame.region.y)) * frame.pixelsPerUnit;
    return image.valid(pixel.toPoint()) && qGray(image.pixel(pixel.toPoint())) < 128;
}

QSize sizeOf(const api::PngImage &crop) {
    return QImage::fromData(QByteArray::fromBase64(crop.pngBase64.toLatin1()), "PNG").size();
}

void sharedFrame() {
    for (const qreal scale : {1.0, 2.0})
        for (const QPointF offset : {QPointF(0, 0), QPointF(-20, 30.5)}) {
            const auto group = inkGroup(groupOf({{{60, 119.8}, {90, 119.8}}}), pageAt(offset, scale));
            const QString where = QString("at scale %1 from %2: ").arg(scale).arg(offset.y());
            check(group.has_value(), where + "ink in view has crops");
            if (!group) continue;
            const api::CaptureFrame &frame = group->capture;
            check(dark(frame, frame.inkCrop, {75, 120}) && !dark(frame, frame.pageCrop, {75, 120}),
                  where + "ink shows on its own crop only");
            check(dark(frame, frame.pageCrop, printed) && !dark(frame, frame.inkCrop, printed),
                  where + "print shows on the page crop only");
            const qreal row = (frame.region.y - offset.y()) * scale;
            check(row == std::floor(row), where + "the region starts on a pixel of the page");
            const QSize size = (QSizeF(frame.region.width, frame.region.height) * frame.pixelsPerUnit).toSize();
            check(sizeOf(frame.inkCrop) == size && sizeOf(frame.pageCrop) == size && frame.pixelsPerUnit == scale,
                  where + "both crops have the region's size");
        }
}

void aroundCandidates() {
    DrawnGroup group = groupOf({{{60, 120}, {90, 120}}});
    api::TargetCandidate word;
    word.bounds = {{250, 100, 20, 10}};
    group.candidates = {word};
    const auto cropped = inkGroup(group, pageAt({0, 0}));
    check(cropped && cropped->capture.region.x + cropped->capture.region.width >= 270,
          "the crops reach every candidate in view");
}

void hiddenInk() {
    const DrawnGroup below = groupOf({{{60, 180}, {60, 210}}}), above = groupOf({{{60, 20}, {60, -10}}});
    check(!inkGroup(below, pageAt({0, 0})), "ink running under the view's bottom has no crops");
    check(!inkGroup(above, pageAt({0, 0})), "ink running under the view's top has no crops");
    const auto atEnd = inkGroup(below, pageAt({0, 0}, 2, false, true));
    check(atEnd && dark(atEnd->capture, atEnd->capture.inkCrop, {60, 208}), "ink past the page's end is whole");
    const auto atStart = inkGroup(above, pageAt({0, 0}, 2, true, false));
    check(atStart && dark(atStart->capture, atStart->capture.inkCrop, {60, -8}), "ink above the page is whole");
    const auto aside = inkGroup(groupOf({{{290, 100}, {310, 100}}}), pageAt({0, 0}));
    check(aside && dark(aside->capture, aside->capture.inkCrop, {308, 100}), "ink beside the page is whole");
}

void noPage() {
    PageImage page = pageAt({0, 0});
    page.image.fill(Qt::black);
    check(!inkGroup(groupOf({{{60, 120}, {90, 120}}}), page), "a frame of one colour is not a page");
    page.image = QImage();
    check(!inkGroup(groupOf({{{60, 120}, {90, 120}}}), page), "a failed grab is not a page");
}

void tornStroke() {
    const auto group = inkGroup(groupOf({{{60, 100}, {90, 100}}, {{60, 140}, {90, 140}}}), pageAt({0, 0}));
    check(group && group->strokes.size() == 1 && group->strokes[0].samples.size() == 4,
          "a torn stroke is still one stroke with every sample");
    if (!group) return;
    const std::vector<api::PenSample> &samples = group->strokes[0].samples;
    check(samples[1].elapsedMs == 190 && samples[2].elapsedMs == 260 && samples[2].y == 140,
          "samples keep their order and clock across the tear");
    check(!dark(group->capture, group->capture.inkCrop, {75, 120}), "no ink joins the halves");
}

} // namespace

int main() {
    sharedFrame();
    aroundCandidates();
    hiddenInk();
    noPage();
    tornStroke();
    return failures == 0 ? 0 : 1;
}

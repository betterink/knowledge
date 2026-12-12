#include "PageInkCanvas.h"
#include <QtGui/QPainter>
#include <algorithm>
#include <iterator>

namespace {

QPointF toPoint(const QVariantMap &map) { return {map.value("x").toDouble(), map.value("y").toDouble()}; }

QRectF toRect(const QVariantMap &map) {
    return {toPoint(map), QSizeF(map.value("width").toDouble(), map.value("height").toDouble())};
}

QVariantMap fromRect(const QRectF &rect) {
    return {{"x", rect.x()}, {"y", rect.y()}, {"width", rect.width()}, {"height", rect.height()}};
}

geometry::Stroke toStroke(const QVariant &value) {
    const QVariantMap map = value.toMap();
    geometry::Stroke stroke{map.value("id").toString(), {}, {}};
    for (const QVariant &point : map.value("points").toList())
        stroke.points.append({toPoint(point.toMap()), point.toMap().value("pressure").toDouble()});
    for (const QVariant &anchor : map.value("anchors").toList()) {
        const QVariantMap at = anchor.toMap();
        stroke.anchors.append(at.isEmpty() ? std::nullopt
                                           : std::optional(geometry::Anchor{at.value("id").toString(), toPoint(at)}));
    }
    return stroke;
}

QList<QPointF> positions(const QList<geometry::InkPoint> &points) {
    QList<QPointF> result;
    result.reserve(points.size());
    for (const geometry::InkPoint &point : points)
        result.append(point.at);
    return result;
}

// One segment per sample, as wide as its pressure; a lone press draws a dot.
void drawPath(QPainter *painter, const QList<geometry::InkPoint> &points, const QColor &color, qreal scale,
              bool lasso) {
    for (qsizetype i = 0; i < points.size(); ++i) {
        const geometry::InkPoint &point = points[i];
        const geometry::InkPoint &previous = points[std::max<qsizetype>(0, i - 1)];
        const qreal width = scale * (lasso ? 1 : 2 + (previous.pressure + point.pressure) * 2.5);
        painter->setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->drawLine(previous.at, point.at + QPointF(i == 0 ? 0.01 : 0, 0));
    }
}

} // namespace

PageInkCanvas::PageInkCanvas(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &PageInkCanvas::changed, this, [this] { update(); });
    connect(this, &PageInkCanvas::samplesChanged, this, [this] { update(); });
}

void PageInkCanvas::setBlocks(const QVariantList &blocks) {
    m_blockValues = blocks;
    m_blocks.clear();
    m_anchorBlocks.clear();
    m_bounds.clear();
    for (const QVariant &value : blocks) {
        const QVariantMap map = value.toMap();
        const geometry::Block block{map.value("id").toString(), toRect(map)};
        m_blocks.append({block, map.value("kind").toString(), map.value("start").toInt(), map.value("end").toInt()});
        m_anchorBlocks.append(block);
        m_bounds.insert(block.id, block.rect);
    }
    emit changed();
}

void PageInkCanvas::setStrokes(const QVariantList &strokes) {
    m_strokeValues = strokes;
    m_strokes.clear();
    std::transform(strokes.begin(), strokes.end(), std::back_inserter(m_strokes), toStroke);
    emit changed();
}

void PageInkCanvas::addSample(QPointF point, qreal pressure, qreal elapsedMs) {
    m_samples.append({point, pressure});
    m_elapsed.append(elapsedMs);
    emit samplesChanged();
}

void PageInkCanvas::clearSamples() {
    if (m_samples.isEmpty()) return;
    m_samples.clear();
    m_elapsed.clear();
    emit samplesChanged();
}

QList<QPointF> PageInkCanvas::samplePoints() const { return positions(m_samples); }

QVariantList PageInkCanvas::samples() const {
    QVariantList result;
    for (qsizetype i = 0; i < m_samples.size(); ++i)
        result.append(QVariantMap{{"x", m_samples[i].at.x()},
                                  {"y", m_samples[i].at.y()},
                                  {"pressure", m_samples[i].pressure},
                                  {"elapsedMs", m_elapsed[i]}});
    return result;
}

QVariantList PageInkCanvas::targets(bool selecting) const {
    const QList<QPointF> points = samplePoints();
    if (points.isEmpty()) return {};
    const auto [top, bottom] =
        std::minmax_element(points.begin(), points.end(), [](QPointF a, QPointF b) { return a.y() < b.y(); });
    const QRectF viewport(m_offset, size());
    QList<PageBlock> covered;
    for (const PageBlock &each : m_blocks) {
        const QRectF &rect = each.block.rect;
        if (rect.bottom() <= viewport.top() || rect.top() >= viewport.bottom()) continue;
        const bool lassoed = std::any_of(points.begin(), points.end(), [&](QPointF p) { return rect.contains(p); })
                             || geometry::insidePolygon(rect.center(), points);
        const bool crossed = bottom->y() >= rect.top() && top->y() <= rect.bottom();
        if (selecting ? lassoed : crossed) covered.append(each);
    }
    std::stable_sort(covered.begin(), covered.end(),
                     [](const PageBlock &a, const PageBlock &b) { return a.start < b.start; });
    QVariantList result;
    for (const PageBlock &each : covered)
        result.append(QVariantMap{{"id", each.block.id},
                                  {"kind", each.kind},
                                  {"start", each.start},
                                  {"end", each.end},
                                  {"markdown", m_source.mid(each.start, each.end - each.start)},
                                  {"bounds", fromRect(each.block.rect)}});
    return result;
}

QStringList PageInkCanvas::erased(qreal radius) const {
    const QList<QPointF> eraser = samplePoints();
    QStringList ids;
    for (const geometry::Stroke &stroke : m_strokes) {
        const auto paths = geometry::strokePaths(stroke, m_bounds);
        if (std::any_of(paths.begin(), paths.end(), [&](const QList<geometry::InkPoint> &path) {
                return geometry::hits(eraser, positions(path), radius);
            }))
            ids.append(stroke.id);
    }
    return ids;
}

QVariantList PageInkCanvas::sampleAnchors() const {
    QVariantList result;
    for (const geometry::InkPoint &sample : m_samples) {
        const auto found = geometry::anchor(sample.at, m_anchorBlocks);
        result.append(found
                          ? QVariant(QVariantMap{{"id", found->id}, {"x", found->offset.x()}, {"y", found->offset.y()}})
                          : QVariant::fromValue(nullptr));
    }
    return result;
}

void PageInkCanvas::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(-m_offset);
    QColor highlight = m_inkColor;
    highlight.setAlphaF(0.10f);
    for (const QVariant &target : m_selection) {
        const auto rect = m_bounds.constFind(target.toMap().value("id").toString());
        if (rect != m_bounds.constEnd()) painter->fillRect(*rect, highlight);
    }
    for (const geometry::Stroke &stroke : m_strokes)
        for (const auto &path : geometry::strokePaths(stroke, m_bounds))
            drawPath(painter, path, m_inkColor, m_unit, false);
    if (m_showSamples) drawPath(painter, m_samples, m_selecting ? m_lassoColor : m_inkColor, m_unit, m_selecting);
}

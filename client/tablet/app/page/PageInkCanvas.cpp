#include "PageInkCanvas.h"
#include "InkStore.h"
#include "TargetCandidates.h"
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

// Largest change in a placed segment that still joins it, in dp.
constexpr qreal splitTolerance = 8;

// A visible label, its content origin and its block's loader.
struct Label {
    const InlineLayout *layout;
    QPointF origin;
    SourceSpan span;
    const QQuickItem *loader;
};

// A laid-out block's rect, source start, labels and loaders.
struct Slot {
    QRectF rect;
    qsizetype start; // Set only without labels.
    QList<Label> labels;
    QList<const QQuickItem *> loaders; // Its own, then nested blocks'.
};
using Page = QList<Slot>;

QPointF toPoint(const QVariantMap &map) { return {map.value("x").toDouble(), map.value("y").toDouble()}; }

QRectF toRect(const QVariantMap &map) {
    return {toPoint(map), QSizeF(map.value("width").toDouble(), map.value("height").toDouble())};
}

QVariantMap fromRect(const QRectF &rect) {
    return {{"x", rect.x()}, {"y", rect.y()}, {"width", rect.width()}, {"height", rect.height()}};
}

// A recorded stroke's points with their anchors.
QList<geometry::Sample> toSamples(const QVariantMap &stroke) {
    const QVariantList points = stroke.value("points").toList(), anchors = stroke.value("anchors").toList();
    QList<geometry::Sample> samples;
    for (qsizetype i = 0; i < points.size(); ++i) {
        const QVariantMap point = points[i].toMap();
        samples.append({{toPoint(point), point.value("pressure").toDouble(), point.value("elapsedMs").toDouble()},
                        toAnchor(QJsonObject::fromVariantMap(anchors.value(i).toMap()))});
    }
    return samples;
}

QList<QPointF> positions(const QList<geometry::InkPoint> &path) {
    QList<QPointF> result;
    result.reserve(path.size());
    for (const geometry::InkPoint &point : path)
        result.append(point.at);
    return result;
}

// The source under the samples' text anchors.
std::optional<geometry::TextRange> textRange(const QList<geometry::Sample> &samples) {
    std::optional<geometry::TextRange> range;
    for (const geometry::Sample &sample : samples) {
        const auto *text = sample.anchor ? std::get_if<TextAnchor>(&*sample.anchor) : nullptr;
        if (!text) continue;
        if (!range) range = {text->offset, text->offset};
        range = {std::min(range->start, text->offset), std::max(range->end, text->offset)};
    }
    return range;
}

// Adds item's labels and nested loaders; loader draws item.
void addLabels(const QQuickItem *item, const QQuickItem *loader, const QQuickItem *content, Slot &slot) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible()) continue;
        const auto *label = qobject_cast<const InlineLayout *>(child);
        if (const auto span = label ? label->span() : std::nullopt)
            slot.labels.append({label, label->mapToItem(content, QPointF()), *span, loader});
        const bool nested = child->metaObject()->indexOfProperty("content") >= 0;
        if (nested) slot.loaders.append(child);
        addLabels(child, nested ? child : loader, content, slot);
    }
}

// The block slots content lays out now, with their labels.
Page laidOut(const QQuickItem *content) {
    Page page;
    for (QQuickItem *child : content ? content->childItems() : QList<QQuickItem *>()) {
        if (child->metaObject()->indexOfProperty("block") < 0 || child->height() <= 0) continue;
        Slot slot{QRectF(child->position(), child->size()), 0, {}, {child}};
        addLabels(child, child, content, slot);
        if (slot.labels.isEmpty()) slot.start = child->property("block").toMap().value("start").toLongLong();
        page.append(slot);
    }
    return page;
}

qreal distance(const QRectF &rect, QPointF point) {
    return std::hypot(std::max({rect.left() - point.x(), point.x() - rect.right(), 0.0}),
                      std::max({rect.top() - point.y(), point.y() - rect.bottom(), 0.0}));
}

// In the vertically nearest slot: text, its nearest line, or the slot itself.
std::optional<geometry::Probe> probe(const Page &page, QPointF point) {
    const auto gap = [point](const Slot &slot) {
        return std::max({slot.rect.top() - point.y(), point.y() - slot.rect.bottom(), 0.0});
    };
    const auto slot =
        std::min_element(page.begin(), page.end(), [&](const Slot &a, const Slot &b) { return gap(a) < gap(b); });
    if (slot == page.end()) return std::nullopt;
    if (slot->labels.isEmpty()) return geometry::MarginHit{slot->start, slot->rect.topLeft()};
    const auto apart = [point](const Label &label) { return distance({label.origin, label.layout->size()}, point); };
    const Label &label = *std::min_element(slot->labels.begin(), slot->labels.end(),
                                           [&](const Label &a, const Label &b) { return apart(a) < apart(b); });
    const QPointF local = point - label.origin;
    const LineHit hit = *label.layout->lineAt(local);
    if (!hit.onText) return geometry::MarginHit{hit.line.start, label.origin + hit.line.rect.topLeft()};
    const SourcePosition at = *label.layout->positionAt(local);
    const auto affinity = at.affinity == Affinity::Before ? TextAnchor::Affinity::Before : TextAnchor::Affinity::After;
    return geometry::TextHit{at.offset, affinity, label.origin + *label.layout->caretPoint(at)};
}

// A text anchor's caret, else its line's or slot's top-left.
std::optional<QPointF> place(const Page &page, const Anchor &anchor) {
    const auto *text = std::get_if<TextAnchor>(&anchor);
    const qsizetype offset = text ? text->offset : std::get<MarginAnchor>(anchor).lineOffset;
    for (const Slot &slot : page) {
        if (!text && slot.labels.isEmpty() && slot.start == offset) return slot.rect.topLeft();
        for (const Label &label : slot.labels) {
            if (offset < label.span.start || offset > label.span.end) continue;
            if (!text) return label.origin + label.layout->lineContaining(offset)->rect.topLeft();
            const auto affinity = text->affinity == TextAnchor::Affinity::Before ? Affinity::Before : Affinity::After;
            return label.origin + *label.layout->caretPoint({offset, affinity});
        }
    }
    return std::nullopt;
}

geometry::Place placeIn(const Page &page) {
    return [&page](const Anchor &anchor) { return place(page, anchor); };
}

QList<QList<geometry::InkPoint>> placed(const QList<geometry::Sample> &samples, const Page &page, qreal unit) {
    return geometry::placeStroke(samples, placeIn(page), splitTolerance * unit);
}

SourceSpan toSpan(const QVariantMap &map) { return {map.value("start").toLongLong(), map.value("end").toLongLong()}; }

// Every block that ink can target, nested ones included.
QList<TargetBlock> targetBlocks(const Page &page, const QQuickItem *content) {
    const auto rectOf = [content](const QQuickItem *item) { return item->mapRectToItem(content, {{}, item->size()}); };
    QList<TargetBlock> blocks;
    for (const Slot &slot : page)
        for (const QQuickItem *loader : slot.loaders) {
            const QVariantMap block = loader->property("block").toMap();
            if (block.value("kind") == "baseEmbed") continue;
            TargetBlock target{block.value("id").toString(), toSpan(block), rectOf(loader), {}, std::nullopt};
            for (const Label &label : slot.labels)
                if (label.loader == loader) target.labels.append({label.layout, label.origin});
            // Only tasks have a marker; their items have a checkbox.
            if (const QVariantMap marker = block.value("marker").toMap(); !marker.isEmpty()) {
                const auto *task = loader->property("content").value<QQuickItem *>();
                target.box = {toSpan(marker), rectOf(task->property("checkbox").value<QQuickItem *>())};
            }
            blocks.append(target);
        }
    return blocks;
}

// Each laid-out block's wire kind by id; unknown kinds draw as unsupported.
QHash<QString, api::BlockKind> blockKinds(const Page &page) {
    static const QHash<QString, api::BlockKind> names{{"heading", api::BlockKind::HEADING},
                                                      {"paragraph", api::BlockKind::PARAGRAPH},
                                                      {"listItem", api::BlockKind::LIST_ITEM},
                                                      {"task", api::BlockKind::TASK},
                                                      {"quote", api::BlockKind::QUOTE},
                                                      {"callout", api::BlockKind::CALLOUT},
                                                      {"codeBlock", api::BlockKind::CODE_BLOCK},
                                                      {"table", api::BlockKind::TABLE},
                                                      {"thematicBreak", api::BlockKind::THEMATIC_BREAK},
                                                      {"embed", api::BlockKind::EMBED}};
    QHash<QString, api::BlockKind> kinds;
    for (const Slot &slot : page)
        for (const QQuickItem *loader : slot.loaders) {
            const QVariantMap block = loader->property("block").toMap();
            kinds.insert(block.value("id").toString(),
                         names.value(block.value("kind").toString(), api::BlockKind::UNSUPPORTED));
        }
    return kinds;
}

// Where item and each visible item in it draws, within its parent.
void addRects(const QQuickItem *item, QList<QRectF> &rects) {
    rects.append({item->position(), item->size()});
    for (const QQuickItem *child : item->childItems())
        if (child->isVisible()) addRects(child, rects);
}

// The wire's kind and its name.
std::pair<api::TargetKind, QString> onWire(TargetKind kind) {
    switch (kind) {
    case TargetKind::Word: return {api::TargetKind::WORD, "WORD"};
    case TargetKind::Range: return {api::TargetKind::RANGE, "RANGE"};
    case TargetKind::Gap: return {api::TargetKind::GAP, "GAP"};
    case TargetKind::TaskBox: return {api::TargetKind::TASK_BOX, "TASK_BOX"};
    case TargetKind::Block: return {api::TargetKind::BLOCK, "BLOCK"};
    }
    Q_UNREACHABLE();
}

} // namespace

bool agree(const PageLayout &a, const PageLayout &b) {
    if (a.source != b.source || a.columnWidth != b.columnWidth) return false;
    for (auto block = a.blocks.begin(); block != a.blocks.end(); ++block) {
        const auto other = b.blocks.find(block.key());
        if (other != b.blocks.end() && *other != *block) return false;
    }
    return true;
}

PageInkCanvas::PageInkCanvas(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &PageInkCanvas::changed, this, &QQuickItem::polish);
    connect(this, &PageInkCanvas::samplesChanged, this, &QQuickItem::polish);
}

void PageInkCanvas::setBlocks(const QVariantList &blocks) {
    m_blockValues = blocks;
    m_blocks.clear();
    m_bounds.clear();
    for (const QVariant &value : blocks) {
        const QVariantMap map = value.toMap();
        const geometry::Block block{map.value("id").toString(), toRect(map)};
        m_blocks.append({block, map.value("kind").toString(), map.value("start").toInt(), map.value("end").toInt()});
        m_bounds.insert(block.id, block.rect);
    }
    emit changed();
}

void PageInkCanvas::setStrokes(const QVariantList &strokes) {
    m_strokeValues = strokes;
    m_strokes.clear();
    for (const QVariant &value : strokes) {
        const QVariantMap map = value.toMap();
        const QVariantList points = map.value("points").toList();
        const qreal endMs = points.value(points.size() - 1).toMap().value("elapsedMs").toDouble();
        m_strokes.append({map.value("id").toString(), map.value("groupId").toString(), map.value("accepts").toString(),
                          endMs, toSamples(map)});
    }
    emit changed();
}

void PageInkCanvas::setContent(QQuickItem *content) {
    if (m_content == content) return;
    m_content = content;
    emit changed();
}

void PageInkCanvas::addSample(QPointF point, qreal pressure, qreal elapsedMs) {
    const Page page = laidOut(m_content);
    const std::optional<Anchor> previous = m_samples.isEmpty() ? std::nullopt : m_samples.last().anchor;
    const geometry::ProbeAt probeAt = [&page](QPointF at) { return probe(page, at); };
    m_samples.append({{point, pressure, elapsedMs}, geometry::anchorSample(point, previous, probeAt, placeIn(page))});
    if (m_eraser > 0) {
        // Only the newest part, so a long drag stays quick.
        const QList<QPointF> part{m_samples[std::max<qsizetype>(0, m_samples.size() - 2)].point.at, point};
        for (const DrawnStroke &stroke : m_paths)
            for (const auto &path : stroke.paths)
                if (!m_fading.contains(stroke.id) && geometry::hits(part, positions(path), m_eraser))
                    m_fading.insert(stroke.id);
    }
    emit samplesChanged();
}

void PageInkCanvas::clearSamples() {
    if (m_samples.isEmpty()) return;
    m_samples.clear();
    m_fading.clear();
    emit samplesChanged();
}

QList<QPointF> PageInkCanvas::samplePoints() const {
    QList<QPointF> points;
    for (const QList<geometry::InkPoint> &path : placed(m_samples, laidOut(m_content), m_unit))
        points += positions(path);
    return points;
}

QVariantList PageInkCanvas::samples() const {
    QVariantList result;
    for (const geometry::Sample &sample : m_samples)
        result.append(QVariantMap{{"x", sample.point.at.x()},
                                  {"y", sample.point.at.y()},
                                  {"pressure", sample.point.pressure},
                                  {"elapsedMs", sample.point.elapsedMs}});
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

QStringList PageInkCanvas::erased() const {
    const QList<QPointF> eraser = samplePoints();
    const Page page = laidOut(m_content);
    QStringList ids;
    for (const PageStroke &stroke : m_strokes) {
        const auto paths = placed(stroke.samples, page, m_unit);
        if (std::any_of(paths.begin(), paths.end(), [&](const QList<geometry::InkPoint> &path) {
                return geometry::hits(eraser, positions(path), m_eraser);
            }))
            ids.append(stroke.id);
    }
    return ids;
}

QString PageInkCanvas::groupFor(const QString &accepts) const {
    const Page page = laidOut(m_content);
    QList<geometry::GroupedStroke> joinable;
    for (const PageStroke &stroke : m_strokes) {
        if (stroke.accepts != accepts) continue;
        for (const QList<geometry::InkPoint> &path : placed(stroke.samples, page, m_unit))
            joinable.append({stroke.groupId, positions(path), stroke.endMs, textRange(stroke.samples)});
    }
    const geometry::NewStroke stroke{samplePoints(), m_samples.first().point.elapsedMs, textRange(m_samples)};
    return geometry::groupFor(stroke, joinable, m_source, m_unit).value_or(QString());
}

std::vector<api::TargetCandidate> PageInkCanvas::candidates(const QString &groupId) const {
    const Page page = laidOut(m_content);
    QList<QList<QPointF>> paths;
    for (const PageStroke &stroke : m_strokes) {
        if (stroke.groupId != groupId || stroke.accepts == "localOnly") continue;
        for (const QList<geometry::InkPoint> &path : placed(stroke.samples, page, m_unit))
            paths.append(positions(path));
    }
    const QHash<QString, api::BlockKind> kinds = blockKinds(page);
    std::vector<api::TargetCandidate> candidates;
    // The wire has no field for safe.
    for (const Target &target : targetsUnder(paths, targetBlocks(page, m_content), m_source, m_unit)) {
        const auto [start, end] = target.span;
        const auto [kind, name] = onWire(target.kind);
        std::vector<api::ContentRect> bounds;
        for (const QRectF &rect : target.bounds)
            bounds.push_back({rect.x(), rect.y(), rect.width(), rect.height()});
        candidates.push_back({QString("%1:%2:%3").arg(name).arg(start).arg(end), target.blockId, kind, int(start),
                              int(end), m_source.mid(start, end - start), bounds, std::nullopt,
                              kinds.value(target.blockId)});
    }
    return candidates;
}

std::optional<DrawnGroup> PageInkCanvas::drawn(const QString &groupId) const {
    const Page page = laidOut(m_content);
    DrawnGroup group{groupId, {}, candidates(groupId), m_inkColor, m_unit};
    for (const PageStroke &stroke : m_strokes) {
        if (stroke.groupId != groupId || stroke.accepts == "localOnly") continue;
        const auto paths = placed(stroke.samples, page, m_unit);
        const auto count = std::accumulate(paths.begin(), paths.end(), qsizetype(0),
                                           [](qsizetype sum, const auto &path) { return sum + path.size(); });
        if (count == 0 || count != stroke.samples.size()) return std::nullopt;
        group.strokes.append({stroke.id, paths});
    }
    if (group.strokes.isEmpty()) return std::nullopt;
    const auto startMs = [](const DrawnStroke &stroke) { return stroke.paths.first().first().elapsedMs; };
    std::stable_sort(group.strokes.begin(), group.strokes.end(),
                     [&](const DrawnStroke &a, const DrawnStroke &b) { return startMs(a) < startMs(b); });
    return group;
}

PageLayout PageInkCanvas::layout() const {
    PageLayout layout{m_source, 0, {}};
    for (const Slot &slot : laidOut(m_content)) {
        const QQuickItem *item = slot.loaders.first();
        layout.columnWidth = slot.rect.width();
        addRects(item, layout.blocks[item->property("block").toMap().value("id").toString()]);
    }
    return layout;
}

QStringList PageInkCanvas::groupIds() const {
    QStringList ids;
    for (const PageStroke &stroke : m_strokes)
        if (!ids.contains(stroke.groupId)) ids.append(stroke.groupId);
    return ids;
}

QSet<QString> PageInkCanvas::strokeIds(const QString &groupId) const {
    QSet<QString> ids;
    for (const PageStroke &stroke : m_strokes)
        if (stroke.groupId == groupId) ids.insert(stroke.id);
    return ids;
}

QStringList PageInkCanvas::candidateIds(const QString &groupId) const {
    QStringList ids;
    for (const api::TargetCandidate &candidate : candidates(groupId))
        ids.append(candidate.id);
    return ids;
}

QVariantList PageInkCanvas::sampleAnchors() const {
    QVariantList result;
    for (const geometry::Sample &sample : m_samples)
        result.append(sample.anchor ? QVariant(toJson(*sample.anchor).toVariantMap()) : QVariant::fromValue(nullptr));
    return result;
}

bool PageInkCanvas::touches(const QString &kind) const {
    const QList<QPointF> points = samplePoints();
    return std::any_of(m_blocks.begin(), m_blocks.end(), [&](const PageBlock &each) {
        return each.kind == kind
               && std::any_of(points.begin(), points.end(), [&](QPointF p) { return each.block.rect.contains(p); });
    });
}

void PageInkCanvas::updatePolish() {
    const Page page = laidOut(m_content);
    m_paths.clear();
    for (const PageStroke &stroke : m_strokes)
        m_paths.append({stroke.id, placed(stroke.samples, page, m_unit)});
    m_samplePaths = placed(m_samples, page, m_unit);
    update();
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
    if (m_eraser > 0) {
        QColor band = m_inkColor;
        band.setAlphaF(0.12f);
        painter->setPen(QPen(band, 2 * m_eraser, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (const auto &path : m_samplePaths)
            painter->drawPolyline(positions(path));
    }
    for (const DrawnStroke &stroke : m_paths)
        for (const auto &path : stroke.paths)
            drawPath(painter, path, m_fading.contains(stroke.id) ? QColor(180, 180, 180) : m_inkColor, m_unit, false);
    if (m_eraser > 0) return;
    for (const auto &path : m_samplePaths)
        drawPath(painter, path, m_selecting ? m_lassoColor : m_inkColor, m_unit, m_selecting);
}

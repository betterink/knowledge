#include "PageInkCanvas.h"
#include "InkStore.h"
#include "TargetCandidates.h"
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QStyleHints>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace {

// Largest change in a placed segment that still joins it, in dp.
constexpr qreal splitTolerance = 8;
// Fades ink to this alpha, as StrokeSurface::preview does.
constexpr int fadedInk = 85;
// Gap between the points an eraser counts, in dp.
constexpr qreal trailStep = 3;
// Black at this alpha turns paper to Wash.
constexpr int rubberBand = 20;
// From picked ink to its outline, in dp.
constexpr qreal pickedGap = 8;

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

// A cut stroke's parts share its captured id and grain.
int strokeNumber(const QString &capturedId) { return QUuid::fromString(capturedId).data2; }

// Eased as StrokeSurface::append does.
qreal widthAt(const InkPen::Style &pen, const geometry::InkPoint &point, const geometry::InkPoint &before) {
    return (InkPen::width(pen, point.pressure, point.at - before.at) + before.width) / 2;
}

// A recorded stroke's points with their anchors.
QList<geometry::Sample> toSamples(const InkStroke &stroke, const InkPen::Style &pen) {
    const QJsonArray points = stroke.capture["points"].toArray(), anchors = stroke.capture["anchors"].toArray();
    QList<geometry::Sample> samples;
    samples.reserve(points.size());
    for (qsizetype i = 0; i < points.size(); ++i) {
        const QJsonObject point = points[i].toObject();
        auto anchor = size_t(i) < stroke.anchors.size() ? stroke.anchors[size_t(i)] : std::nullopt;
        if (!anchor) anchor = toAnchor(anchors[i].toObject());
        geometry::InkPoint sample{QPointF(point["x"].toDouble(), point["y"].toDouble()), point["pressure"].toDouble(),
                                  point["elapsedMs"].toDouble()};
        sample.width = samples.isEmpty()
                           ? stroke.capture["startWidth"].toDouble(InkPen::width(pen, sample.pressure, {}))
                           : widthAt(pen, sample, samples.last().point);
        samples.append({sample, anchor});
    }
    return samples;
}

// A run of a stroke's samples as a stroke of its own.
InkStroke part(InkStroke stroke, const geometry::Run &run, qreal startWidth) {
    const auto cut = [&](const QString &key) {
        if (!stroke.capture.contains(key)) return;
        const QJsonArray all = stroke.capture[key].toArray();
        QJsonArray some;
        for (qsizetype i = run.begin; i < std::min(run.end, all.size()); ++i)
            some.append(all[i]);
        stroke.capture[key] = some;
    };
    stroke.id = {QUuid::createUuid()};
    stroke.capture["startWidth"] = startWidth;
    cut("points");
    cut("anchors");
    const auto end = std::min(size_t(run.end), stroke.anchors.size());
    const auto begin = std::min(size_t(run.begin), end);
    stroke.anchors = {stroke.anchors.begin() + qptrdiff(begin), stroke.anchors.begin() + qptrdiff(end)};
    return stroke;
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

qreal rise(const Anchor &anchor) {
    return std::visit([](const auto &each) { return each.dy; }, anchor);
}

// What the laid-out blocks cover.
QRectF extentOf(const Page &page) {
    QRectF extent;
    for (const Slot &slot : page)
        extent |= slot.rect;
    return extent;
}

// Where every block and text lies.
QList<QRectF> rectsOf(const Page &page) {
    QList<QRectF> rects;
    for (const Slot &slot : page) {
        rects.append(slot.rect);
        for (const Label &label : slot.labels)
            rects.append({label.origin, label.layout->size()});
    }
    return rects;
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

// Anchors the sample after previous to what lies at point.
std::optional<Anchor> anchorIn(const Page &page, QPointF point, const std::optional<Anchor> &previous) {
    return geometry::anchorSample(point, previous, [&page](QPointF at) { return probe(page, at); }, placeIn(page));
}

Anchor shifted(Anchor anchor, QPointF shift) {
    std::visit(
        [shift](auto &each) {
            each.dx += shift.x();
            each.dy += shift.y();
        },
        anchor);
    return anchor;
}

// A stroke carried by shift; samples not laid out keep their text.
InkStroke moved(InkStroke stroke, const QList<geometry::Sample> &samples, QPointF shift, const Page &page) {
    QJsonArray points = stroke.capture["points"].toArray(), anchors;
    std::optional<Anchor> anchor;
    stroke.id = {QUuid::createUuid()};
    stroke.anchors.clear();
    for (qsizetype i = 0; i < samples.size(); ++i) {
        const std::optional<QPointF> at = geometry::placeSample(samples[i], placeIn(page));
        anchor = at ? anchorIn(page, *at + shift, anchor) : shifted(*samples[i].anchor, shift);
        stroke.anchors.push_back(anchor);
        anchors.append(anchor ? toJson(*anchor) : QJsonValue());
        QJsonObject point = points[i].toObject();
        point["x"] = point["x"].toDouble() + shift.x();
        point["y"] = point["y"].toDouble() + shift.y();
        points[i] = point;
    }
    stroke.capture["points"] = points;
    stroke.capture["anchors"] = anchors;
    return stroke;
}

// A copied stroke as a new one, elsewhere and later.
InkStroke pasted(const InkPath &copy, QPointF shift, qreal laterMs, const GroupId &groupId, const QString &sourceHash,
                 const Page &page) {
    InkStroke stroke{{QUuid::createUuid()}, groupId, sourceHash, {}, {}};
    QJsonArray points, anchors;
    std::optional<Anchor> anchor;
    for (const geometry::InkPoint &point : copy.points) {
        const QPointF at = point.at + shift;
        anchor = anchorIn(page, at, anchor);
        stroke.anchors.push_back(anchor);
        anchors.append(anchor ? toJson(*anchor) : QJsonValue());
        points.append(QJsonObject{
            {"x", at.x()}, {"y", at.y()}, {"pressure", point.pressure}, {"elapsedMs", point.elapsedMs + laterMs}});
    }
    stroke.capture = {{"id", stroke.id.uuid.toString(QUuid::WithoutBraces)},
                      {"sourceHash", sourceHash},
                      {"points", points},
                      {"anchors", anchors},
                      {"pen", InkPen::toJson(copy.pen)},
                      {"startWidth", copy.points.first().width}};
    return stroke;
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

// What the line to point i covers, soft edges included.
QRectF lineBounds(const QList<geometry::InkPoint> &path, qsizetype i, qreal unit) {
    const qreal reach = path[i].width * unit / 2 + 1;
    return QRectF(path[std::max<qsizetype>(0, i - 1)].at, path[i].at)
        .normalized()
        .adjusted(-reach, -reach, reach, reach);
}

QRectF bounds(const QList<geometry::InkPoint> &path, qreal unit, qsizetype from = 0) {
    QRectF rect;
    for (qsizetype i = from; i < path.size(); ++i)
        rect |= lineBounds(path, i, unit);
    return rect;
}

// What must repaint when before becomes after; a path that only grew repaints its new end.
QRectF changedInk(const QList<InkPath> &before, const QList<InkPath> &after, qreal unit) {
    const auto same = [](const geometry::InkPoint &a, const geometry::InkPoint &b) {
        return a.at == b.at && a.pressure == b.pressure && a.width == b.width;
    };
    QRectF rect;
    for (qsizetype i = 0; i < std::max(before.size(), after.size()); ++i) {
        const InkPath was = before.value(i), now = after.value(i);
        const bool grew = was.pen == now.pen && was.stroke == now.stroke && was.points.size() <= now.points.size()
                          && std::equal(was.points.begin(), was.points.end(), now.points.begin(), same);
        rect |= grew ? bounds(now.points, unit, was.points.size()) : was.area | now.area;
    }
    return rect;
}

// Whether paths' ink lies within radius of a point.
bool inked(QPointF at, const QList<InkPath> &paths, qreal radius, qreal unit) {
    const QRectF around(at - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
    return std::any_of(paths.begin(), paths.end(), [&](const InkPath &path) {
        if (!path.area.intersects(around)) return false;
        for (qsizetype i = 0; i < path.points.size(); ++i)
            if (lineBounds(path.points, i, unit).intersects(around)
                && geometry::hits({at}, {path.points[std::max<qsizetype>(0, i - 1)].at, path.points[i].at},
                                  radius + path.points[i].width * unit / 2))
                return true;
        return false;
    });
}

// Points one step apart along the paths.
QList<QPointF> trail(const QList<InkPath> &paths, qreal step) {
    QList<QPointF> points;
    for (const InkPath &path : paths) {
        points.append(path.points.first().at);
        for (const geometry::InkPoint &point : path.points) {
            const QLineF gap(points.last(), point.at);
            const int steps = int(gap.length() / step);
            for (int each = 1; each <= steps; ++each)
                points.append(gap.pointAt(each * step / gap.length()));
        }
    }
    return points;
}

// A word that is struck or could be.
struct ErasableWord {
    const TargetBlock *block;
    PaintedWord painted;
    bool struck;
    bool held = false; // Under the eraser or inside its outline.
    // Whether any of its painted parts passes test.
    template <class Test> bool any(Test test) const {
        return std::any_of(painted.bounds.begin(), painted.bounds.end(), test);
    }
};

// Whether span shares source with any of spans.
template <class Span, class Spans> bool meetsAny(const Span &span, const Spans &spans) {
    return std::any_of(spans.begin(), spans.end(),
                       [&span](const auto &each) { return each.start < span.end && span.start < each.end; });
}

// Counts a held word, or the ink over it.
void hold(ErasableWord &word, bool ink, geometry::Coverage &covered) {
    word.held = true;
    ++(ink ? covered.ink : word.struck ? covered.strike : covered.text);
}

// Holds the words whose middle outline winds around.
geometry::Coverage enclose(QList<ErasableWord> &words, const QPolygonF &outline, const QList<InkPath> &faded) {
    const auto inside = [&outline](const QRectF &rect) {
        return outline.containsPoint(rect.center(), Qt::WindingFill);
    };
    const auto inkOver = [&faded](const QRectF &rect) {
        return std::any_of(faded.begin(), faded.end(),
                           [&rect](const InkPath &path) { return path.area.intersects(rect); });
    };
    geometry::Coverage covered;
    for (ErasableWord &word : words)
        if (word.any(inside)) hold(word, word.any(inkOver), covered);
    covered.ink += std::count_if(faded.begin(), faded.end(), [&words](const InkPath &path) {
        return std::none_of(words.begin(), words.end(), [&path](const ErasableWord &word) {
            return word.held && word.any([&path](const QRectF &rect) { return path.area.intersects(rect); });
        });
    });
    return covered;
}

// Holds the words under a rubber's points.
geometry::Coverage rub(QList<ErasableWord> &words, const QList<QPointF> &points, const QList<InkPath> &faded,
                       qreal radius, qreal unit) {
    geometry::Coverage covered;
    for (const QPointF at : points) {
        const bool ink = inked(at, faded, radius, unit);
        const auto under = std::find_if(words.begin(), words.end(), [at](const ErasableWord &word) {
            return word.any([at](const QRectF &rect) { return rect.contains(at); });
        });
        if (under != words.end()) hold(*under, ink, covered);
        else covered.ink += ink;
    }
    return covered;
}

// Whether core deleted a strike's text, or may have.
bool deleted(const InkState &ink, const GroupId &strike) {
    const auto holds = [&strike](const Member &member) { return member.groupId == strike; };
    return std::holds_alternative<Applied>(ink.groups.at(strike).phase)
           || std::any_of(ink.edits.begin(), ink.edits.end(), [&holds](const auto &entry) {
                  const std::vector<Member> &members = entry.second.contributors;
                  return std::holds_alternative<Applying>(entry.second.state)
                         && std::any_of(members.begin(), members.end(), holds);
              });
}

// The shown revision's text and strikes.
struct StruckText {
    QString source, hash;
    QList<TargetBlock> blocks;
    // Strikes on deleted text take no eraser.
    QList<Strike> strikes, gone;

    QList<ErasableWord> wordsIn(const QRectF &reach) const {
        QList<ErasableWord> words;
        for (const TargetBlock &block : blocks)
            if (block.rect.intersects(reach))
                for (const PaintedWord &word : paintedWords(block, blocks, source))
                    if (const bool struck = meetsAny(word.span, strikes);
                        (struck || word.safe) && !meetsAny(word.span, gone))
                        words.append({&block, word, struck});
        return words;
    }

    // Strikes block's held words, or restores them if struck.
    void flip(const TargetBlock &block, const QList<ErasableWord> &words, bool struck, Restrike &restrike) const {
        // Where strikes may change: first at the words that flip.
        QList<SourceSpan> changed;
        QSet<qsizetype> chosen;
        for (const ErasableWord &word : words) {
            if (word.block != &block) continue;
            const bool flips = word.held && word.struck == struck;
            if (flips) changed.append(word.painted.span);
            if (word.struck != flips) chosen.insert(word.painted.span.start);
        }
        if (changed.isEmpty()) return;
        const QList<SourceSpan> ranges = strikeRanges(
            block, blocks, source, [&chosen](const PaintedWord &word) { return chosen.contains(word.span.start); });
        for (const SourceSpan range : ranges)
            if (meetsAny(range, changed)) changed.append(range);
        for (const Strike &strike : strikes)
            if (meetsAny(strike, changed)) {
                changed.append({strike.start, strike.end});
                restrike.removed.insert(strike.groupId);
            }
        for (const SourceSpan range : ranges)
            if (meetsAny(range, changed))
                restrike.added.push_back({{QUuid::createUuid()}, range.start, range.end, hash});
    }
};

// The lines that cross out strikes' text.
QList<QRectF> strikeLines(const QList<Strike> &strikes, const Page &page, qreal unit) {
    QList<QRectF> lines;
    for (const Slot &slot : page)
        for (const Label &label : slot.labels)
            for (const Strike &strike : strikes) {
                const qsizetype start = std::max(strike.start, label.span.start);
                const qsizetype end = std::min(strike.end, label.span.end);
                if (start >= end) continue;
                for (const QVariant &fragment : label.layout->fragments(start, end)) {
                    const QRectF rect = fragment.toRectF().translated(label.origin);
                    lines.append({rect.left(), rect.center().y() - unit, rect.width(), 2 * unit});
                }
            }
    return lines;
}

// What must repaint when before becomes after.
QRectF changedLines(const QList<QRectF> &before, const QList<QRectF> &after) {
    QRectF rect;
    for (const QRectF &line : before + after)
        if (!before.contains(line) || !after.contains(line)) rect |= line;
    return rect;
}

// Samples that go, and samples whose line before them goes.
struct Cuts {
    QSet<qsizetype> samples, lines;
};

// What each stroke with faded ink loses when it goes.
QHash<QString, Cuts> cutsBetween(const QList<InkPath> &faded, const QList<InkPath> &kept) {
    QHash<QString, Cuts> cuts;
    for (const InkPath &path : faded)
        for (const geometry::InkPoint &point : path.points) {
            cuts[path.id].samples.insert(point.sample);
            if (point.sample != path.points.first().sample) cuts[path.id].lines.insert(point.sample);
        }
    for (const InkPath &path : kept)
        if (const auto cut = cuts.find(path.id); cut != cuts.end())
            for (const geometry::InkPoint &point : path.points)
                cut->samples.remove(point.sample);
    return cuts;
}

// One path, so that crossing it again darkens nothing.
void drawBand(QPainter &painter, const QList<InkPath> &paths, qreal width, const QRectF &shown, qreal unit) {
    QPainterPath band;
    for (const InkPath &path : paths) {
        bool joined = false;
        for (qsizetype i = 0; i < path.points.size(); ++i) {
            const bool visible = lineBounds(path.points, i, unit).intersects(shown);
            if (visible && !joined) band.moveTo(path.points[std::max<qsizetype>(0, i - 1)].at);
            if (visible) band.lineTo(path.points[i].at + QPointF(i == 0 ? 0.01 : 0, 0));
            joined = visible;
        }
    }
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.strokePath(band, QPen(QColor(0, 0, 0, rubberBand), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
}

void drawStrikes(QPainter &painter, const QList<QRectF> &lines, const QRectF &shown, const QColor &color) {
    for (const QRectF &line : lines)
        if (line.intersects(shown)) painter.fillRect(line, color);
}

// Dashes just inside area, if there is one.
void drawOutline(QPainter &painter, const QRectF &area, const QColor &color, qreal width) {
    if (area.isNull()) return;
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(color, width, Qt::DashLine));
    painter.drawRect(area.adjusted(width, width, -width, -width));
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
    connect(this, &PageInkCanvas::changed, this, [this] {
        m_repaint = m_place = true;
        polish();
    });
    connect(this, &PageInkCanvas::strokesChanged, this, [this] {
        m_place = true;
        polish();
    });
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

void PageInkCanvas::setInkStore(InkStore *store) {
    if (m_inkStore == store) return;
    if (m_inkStore) disconnect(m_inkStore, nullptr, this, nullptr);
    m_inkStore = store;
    if (store) connect(store, &InkStore::changed, this, &PageInkCanvas::readStrokes);
    readStrokes();
}

void PageInkCanvas::setSourceHash(const QString &hash) {
    if (m_sourceHash == hash) return;
    m_sourceHash = hash;
    readStrokes();
}

// Reads only new or moved ink, as a page can hold many strokes.
void PageInkCanvas::readStrokes() {
    QHash<QString, PageStroke> known;
    for (PageStroke &stroke : m_strokes)
        known.insert(stroke.id, std::move(stroke));
    m_strokes.clear();
    static const InkState none;
    const InkState &ink = m_inkStore ? m_inkStore->state() : none;
    for (const auto &[strokeId, stroke] : ink.strokes) {
        if (stroke.placedOn != m_sourceHash) continue;
        const QString id = strokeId.uuid.toString(QUuid::WithoutBraces);
        PageStroke read = known.take(id);
        if (read.id.isEmpty() || read.capture != stroke.capture || read.anchors != stroke.anchors) {
            const InkPen::Style pen = InkPen::toStyle(stroke.capture["pen"].toObject());
            read = {id, {}, {}, 0, 0, pen, toSamples(stroke, pen), stroke.capture, stroke.anchors};
            if (!read.samples.isEmpty()) read.endMs = read.samples.last().point.elapsedMs;
            for (const geometry::Sample &sample : read.samples)
                if (sample.anchor) read.reach = std::max(read.reach, std::abs(rise(*sample.anchor)));
        }
        read.groupId = stroke.groupId.uuid.toString(QUuid::WithoutBraces);
        read.accepts = accepts(ink, stroke.groupId);
        m_strokes.append(std::move(read));
    }
    // Picked ink that an undo took returns unpicked.
    m_picked.strokeIds.removeIf([&known](const QString &id) { return known.contains(id); });
    // Saved ink is ordered by id; draw it in pen order.
    const auto startMs = [](const PageStroke &stroke) {
        return stroke.samples.isEmpty() ? 0 : stroke.samples.first().point.elapsedMs;
    };
    std::stable_sort(m_strokes.begin(), m_strokes.end(),
                     [&](const PageStroke &a, const PageStroke &b) { return startMs(a) < startMs(b); });
    emit strokesChanged();
}

qreal PageInkCanvas::inkReach() const {
    return std::accumulate(m_strokes.begin(), m_strokes.end(), 0.0,
                           [](qreal reach, const PageStroke &stroke) { return std::max(reach, stroke.reach); });
}

void PageInkCanvas::setContent(QQuickItem *content) {
    if (m_content == content) return;
    m_content = content;
    emit changed();
}

void PageInkCanvas::begin(const QString &strokeId, const InkPen::Style &pen) {
    m_pen = pen;
    m_eraser.type = InkPen::Eraser::None;
    m_stroke = strokeNumber(strokeId);
}

void PageInkCanvas::beginErasing(const InkPen::EraserStyle &eraser) {
    m_eraser = eraser;
    m_pen = {InkPen::Type::Fineliner, 1, m_lassoColor};
}

void PageInkCanvas::addSample(QPointF point, qreal pressure, qreal elapsedMs) {
    const Page page = laidOut(m_content);
    const std::optional<Anchor> previous = m_samples.isEmpty() ? std::nullopt : m_samples.last().anchor;
    geometry::InkPoint sample{point, pressure, elapsedMs};
    sample.width = m_selecting                               ? 1
                   : m_eraser.type == InkPen::Eraser::Rubber ? InkPen::eraserWidth(m_eraser.thickness)
                   : m_samples.isEmpty()                     ? InkPen::width(m_pen, pressure, {})
                                                             : widthAt(m_pen, sample, m_samples.last().point);
    m_samples.append({sample, anchorIn(page, point, previous)});
    emit samplesChanged();
}

void PageInkCanvas::clearSamples() {
    if (m_samples.isEmpty()) return;
    m_samples.clear();
    // Shows ink again that was not erased after all.
    m_place |= std::exchange(m_eraser.type, InkPen::Eraser::None) != InkPen::Eraser::None;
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

qreal PageInkCanvas::tapSlip() const { return QGuiApplication::styleHints()->startDragDistance() * m_unit; }

bool PageInkCanvas::tapped() const {
    const qreal slip = tapSlip();
    return std::all_of(m_samples.begin(), m_samples.end(), [&](const geometry::Sample &sample) {
        return QLineF(m_samples.first().point.at, sample.point.at).length() <= slip;
    });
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

void PageInkCanvas::erase(bool onText) {
    if (!m_inkStore) return;
    ensurePolished();
    if (m_eraser.type == InkPen::Eraser::Selection) fade(samplePoints());
    const Restrike restrike = onText ? this->restrike() : Restrike();
    const QHash<QString, Cuts> cuts = cutsBetween(m_faded, m_paths);
    Erase erase;
    for (const PageStroke &stroke : m_strokes) {
        const auto cut = cuts.constFind(stroke.id);
        if (cut == cuts.constEnd()) continue;
        const StrokeId id{QUuid::fromString(stroke.id)};
        erase.strokeIds.insert(id);
        QList<geometry::Run> runs;
        for (qsizetype i = 0; i < stroke.samples.size(); ++i) {
            if (cut->samples.contains(i)) continue;
            if (runs.isEmpty() || runs.last().end < i || cut->lines.contains(i)) runs.append({i, i});
            runs.last().end = i + 1;
        }
        for (const geometry::Run &run : runs)
            erase.kept.push_back(part(m_inkStore->state().strokes.at(id), run, stroke.samples[run.begin].point.width));
    }
    if (!erase.strokeIds.empty()) m_inkStore->dispatch(erase);
    if (!restrike.removed.empty() || !restrike.added.empty()) m_inkStore->dispatch(restrike);
}

QList<Strike> PageInkCanvas::strikes() const {
    QList<Strike> strikes;
    if (m_inkStore)
        for (const auto &[group, strike] : m_inkStore->state().strikes)
            if (strike.placedOn == m_sourceHash) strikes.append(strike);
    return strikes;
}

Restrike PageInkCanvas::restrike() const {
    StruckText text{m_source, m_sourceHash, targetBlocks(laidOut(m_content), m_content), {}, {}};
    for (const Strike &strike : strikes())
        (deleted(m_inkStore->state(), strike.groupId) ? text.gone : text.strikes).append(strike);
    QRectF reach;
    for (const InkPath &path : m_samplePaths)
        reach |= path.area;
    QList<ErasableWord> words = text.wordsIn(reach);
    const std::optional<geometry::Layer> layer = geometry::dominant(
        encircles() ? enclose(words, samplePoints(), m_faded)
                    : rub(words, trail(m_samplePaths, trailStep * m_unit), m_faded, eraserRadius(), m_unit));
    Restrike restrike;
    if (!layer || layer == geometry::Layer::Ink) return restrike;
    for (const TargetBlock &block : text.blocks)
        text.flip(block, words, layer == geometry::Layer::Strike, restrike);
    return restrike;
}

void PageInkCanvas::eraseAll() {
    if (m_strokes.isEmpty()) return;
    Erase erase;
    for (const PageStroke &stroke : m_strokes)
        erase.strokeIds.insert({QUuid::fromString(stroke.id)});
    m_inkStore->dispatch(erase);
}

bool PageInkCanvas::pick() {
    ensurePolished();
    const QPolygonF outline(samplePoints());
    const QRectF reach = outline.boundingRect();
    // Each stroke's points inside, less those outside.
    QHash<QString, int> balance;
    for (const InkPath &path : m_paths)
        for (const geometry::InkPoint &point : path.points) {
            const bool inside = reach.contains(point.at) && outline.containsPoint(point.at, Qt::WindingFill);
            balance[path.id] += inside ? 1 : -1;
        }
    letGo();
    for (const auto &[id, inside] : balance.asKeyValueRange())
        if (inside > 0) m_picked.strokeIds.insert(id);
    return !m_picked.strokeIds.isEmpty();
}

bool PageInkCanvas::holds(QPointF point) {
    ensurePolished();
    return m_pickedArea.contains(point);
}

void PageInkCanvas::carry(QPointF shift) {
    if (m_picked.shift.isNull() && std::hypot(shift.x(), shift.y()) <= tapSlip()) return;
    m_picked.shift = shift;
    polish();
}

void PageInkCanvas::drop() {
    if (m_picked.shift.isNull()) return;
    const Page page = laidOut(m_content);
    const auto [strokeIds, shift] = std::exchange(m_picked, {});
    Erase erase;
    for (const PageStroke &stroke : m_strokes) {
        if (!strokeIds.contains(stroke.id)) continue;
        const StrokeId id{QUuid::fromString(stroke.id)};
        erase.strokeIds.insert(id);
        erase.kept.push_back(moved(m_inkStore->state().strokes.at(id), stroke.samples, shift, page));
        m_picked.strokeIds.insert(erase.kept.back().id.uuid.toString(QUuid::WithoutBraces));
    }
    polish();
    if (!erase.strokeIds.empty()) m_inkStore->dispatch(erase);
}

void PageInkCanvas::erasePicked() {
    Erase erase;
    for (const QString &id : std::as_const(m_picked.strokeIds))
        erase.strokeIds.insert({QUuid::fromString(id)});
    letGo();
    m_inkStore->dispatch(erase);
}

void PageInkCanvas::letGo() {
    m_picked = {};
    polish();
}

CopiedInk PageInkCanvas::copyPicked() const {
    const Page page = laidOut(m_content);
    CopiedInk ink;
    for (const PageStroke &stroke : m_strokes) {
        if (!m_picked.strokeIds.contains(stroke.id)) continue;
        QList<geometry::Sample> samples = stroke.samples;
        // Samples not laid out stay where they were drawn.
        for (geometry::Sample &sample : samples)
            if (!geometry::placeSample(sample, placeIn(page))) sample.anchor.reset();
        for (const QList<geometry::InkPoint> &points : placed(samples, page, m_unit)) {
            ink.strokes.append({stroke.id, stroke.pen, 0, points, bounds(points, m_unit)});
            ink.area |= ink.strokes.last().area;
        }
    }
    return ink;
}

void PageInkCanvas::paste(const CopiedInk &ink, QPointF at, qreal elapsedMs) {
    const Page page = laidOut(m_content);
    const GroupId groupId{QUuid::createUuid()};
    const QPointF shift = at - ink.area.center();
    std::vector<InkStroke> strokes;
    bool localOnly = false;
    letGo();
    for (const InkPath &copy : ink.strokes) {
        // Each follows the last without the pause between them.
        const qreal laterMs = elapsedMs - copy.points.first().elapsedMs;
        elapsedMs = copy.points.last().elapsedMs + laterMs;
        strokes.push_back(pasted(copy, shift, laterMs, groupId, m_sourceHash, page));
        m_picked.strokeIds.insert(strokes.back().id.uuid.toString(QUuid::WithoutBraces));
        localOnly |= touches("baseEmbed", QPolygonF(positions(copy.points)).translated(shift));
    }
    m_inkStore->drawMany(strokes, localOnly);
}

QString PageInkCanvas::groupFor(bool localOnly) {
    ensurePolished();
    const Accepts wanted = localOnly ? Accepts::LocalOnly : Accepts::Convertible;
    QList<geometry::GroupedStroke> joinable;
    for (const PageStroke &stroke : m_strokes) {
        if (stroke.accepts != wanted) continue;
        for (const InkPath &path : *stroke.paths)
            joinable.append({stroke.groupId, positions(path.points), stroke.endMs, textRange(stroke.samples)});
    }
    const geometry::NewStroke stroke{samplePoints(), m_samples.first().point.elapsedMs, textRange(m_samples)};
    return geometry::groupFor(stroke, joinable, m_source, m_unit).value_or(QString());
}

std::vector<api::TargetCandidate> PageInkCanvas::candidates(const QString &groupId) const {
    const Page page = laidOut(m_content);
    QList<QList<QPointF>> paths;
    for (const PageStroke &stroke : m_strokes) {
        if (stroke.groupId != groupId || stroke.accepts == Accepts::LocalOnly) continue;
        for (const QList<geometry::InkPoint> &path : placed(stroke.samples, page, m_unit))
            paths.append(positions(path));
    }
    const QHash<QString, api::BlockKind> kinds = blockKinds(page);
    std::vector<api::TargetCandidate> candidates;
    // The wire has no field for safe.
    for (const Target &target : targetsUnder(paths, targetBlocks(page, m_content), extentOf(page), m_source, m_unit)) {
        const auto [start, end] = target.span;
        const auto [kind, name] = onWire(target.kind);
        std::vector<api::ContentRect> bounds;
        for (const QRectF &rect : target.bounds)
            bounds.push_back({rect.x(), rect.y(), rect.width(), rect.height()});
        candidates.push_back({QString("%1:%2:%3").arg(name).arg(start).arg(end), target.blockId, kind, int(start),
                              int(end), m_source.mid(start, end - start), bounds, std::nullopt,
                              target.blockId.isEmpty() ? std::nullopt : std::optional(kinds.value(target.blockId))});
    }
    return candidates;
}

std::optional<DrawnGroup> PageInkCanvas::drawn(const QString &groupId) const {
    const Page page = laidOut(m_content);
    DrawnGroup group{groupId, {}, candidates(groupId), m_inkColor, m_unit};
    for (const PageStroke &stroke : m_strokes) {
        if (stroke.groupId != groupId || stroke.accepts == Accepts::LocalOnly) continue;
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

QVariantList PageInkCanvas::sampleAnchors() const {
    QVariantList result;
    for (const geometry::Sample &sample : m_samples)
        result.append(sample.anchor ? QVariant(toJson(*sample.anchor).toVariantMap()) : QVariant::fromValue(nullptr));
    return result;
}

bool PageInkCanvas::touches(const QString &kind) const { return touches(kind, samplePoints()); }

bool PageInkCanvas::touches(const QString &kind, const QList<QPointF> &points) const {
    return std::any_of(m_blocks.begin(), m_blocks.end(), [&](const PageBlock &each) {
        return each.kind == kind
               && std::any_of(points.begin(), points.end(), [&](QPointF p) { return each.block.rect.contains(p); });
    });
}

QRectF PageInkCanvas::outlined() const {
    QRectF picked;
    for (const InkPath &path : m_paths)
        if (m_picked.strokeIds.contains(path.id)) picked |= path.area.translated(m_picked.shift);
    const qreal gap = pickedGap * m_unit;
    return picked.isNull() ? picked : picked.adjusted(-gap, -gap, gap, gap);
}

void PageInkCanvas::updatePolish() {
    const Page page = laidOut(m_content);
    const QList<InkPath> faded = m_faded;
    QList<InkPath> samplePaths;
    QRectF dirty;
    qreal below = m_inkBelow;
    // Table columns move without a change signal.
    const QList<QRectF> layout = rectsOf(page);
    const bool moved = std::exchange(m_layout, layout) != layout || m_repaint;
    if (std::exchange(m_place, false) || moved) {
        const QList<QRectF> lines = strikeLines(strikes(), page, m_unit);
        dirty = changedLines(m_strikeLines, lines);
        m_strikeLines = lines;
        m_rubbed = 0;
        m_faded.clear();
        QList<InkPath> paths;
        for (PageStroke &stroke : m_strokes) {
            if (moved || !stroke.paths) {
                stroke.paths.emplace();
                for (const auto &points : placed(stroke.samples, page, m_unit))
                    stroke.paths->append({stroke.id, stroke.pen, strokeNumber(stroke.capture["id"].toString()), points,
                                          bounds(points, m_unit)});
            }
            paths += *stroke.paths;
        }
        dirty |= changedInk(m_paths, paths, m_unit);
        m_paths = paths;
        // A new layout may not hold the ink's blocks yet.
        if (!paths.isEmpty() || m_strokes.isEmpty()) {
            const qreal text = extentOf(page).bottom();
            below = std::accumulate(paths.begin(), paths.end(), 0.0, [text](qreal lowest, const InkPath &path) {
                return std::max(lowest, path.area.bottom() - text);
            });
        }
    }
    for (const auto &points : placed(m_samples, page, m_unit))
        samplePaths.append({{}, m_pen, m_stroke, points, bounds(points, m_unit)});
    // Repaint only new ink, as e-paper is slow to refresh a whole page.
    dirty |= changedInk(m_samplePaths, samplePaths, m_unit);
    m_samplePaths = samplePaths;
    if (m_eraser.type == InkPen::Eraser::Rubber) {
        // Rubs with each piece alone, from its last rubbed sample.
        for (const InkPath &piece : samplePaths) {
            const qsizetype last = m_rubbed - 1 - piece.points.first().sample;
            fade(positions(piece.points).mid(std::max<qsizetype>(0, last)));
        }
        m_rubbed = m_samples.size();
    }
    dirty |= changedInk(faded, m_faded, m_unit);
    const QRectF picked = outlined();
    if (const QRectF before = std::exchange(m_pickedArea, picked); before != picked) {
        dirty |= before | picked;
        emit pickedAreaChanged();
    }
    if (std::exchange(m_repaint, false)) update(boundingRect().toAlignedRect());
    else if (!dirty.isNull()) update(dirty.translated(-m_offset).toAlignedRect());
    // Last, as the page may scroll now.
    if (std::exchange(m_inkBelow, below) != below) emit inkBelowChanged();
}

void PageInkCanvas::fade(const QList<QPointF> &eraser) {
    const qreal radius = eraserRadius();
    const QRectF reach = QPolygonF(eraser).boundingRect().adjusted(-radius, -radius, radius, radius);
    QList<InkPath> kept;
    for (const InkPath &path : m_paths) {
        if (!path.area.intersects(reach)) {
            kept.append(path);
            continue;
        }
        QList<std::optional<QPointF>> points;
        QList<qreal> widths;
        for (const geometry::InkPoint &point : path.points) {
            points.append(point.at);
            widths.append(point.width * m_unit);
        }
        const auto piece = [&](qsizetype begin, qsizetype end) {
            const auto part = path.points.sliced(begin, end - begin);
            return InkPath{path.id, path.pen, path.stroke, part, bounds(part, m_unit)};
        };
        // Faded pieces hold every line that no run draws.
        qsizetype drawn = 0;
        for (const geometry::Run &run : geometry::spared(points, eraser, radius, widths, m_eraser.type)) {
            if (run.begin > 0) m_faded.append(piece(std::max<qsizetype>(0, drawn - 1), run.begin + 1));
            kept.append(piece(run.begin, run.end));
            drawn = run.end;
        }
        if (drawn < path.points.size()) m_faded.append(piece(std::max<qsizetype>(0, drawn - 1), path.points.size()));
    }
    m_paths = kept;
}

void PageInkCanvas::paint(QPainter *painter) {
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(-m_offset);
    const QRectF shown = painter->hasClipping() ? painter->clipBoundingRect() : boundingRect().translated(m_offset);
    const bool rubber = m_eraser.type == InkPen::Eraser::Rubber;
    const QList<InkPath> ink = m_selecting || rubber ? m_paths : m_paths + m_samplePaths;
    const auto drawInk = [&](const QList<InkPath> &paths, bool highlights) {
        for (const auto &[id, pen, stroke, points, area] : paths) {
            const QPointF shift = m_picked.strokeIds.contains(id) ? m_picked.shift : QPointF();
            const QRectF seen = shown.translated(-shift);
            if ((pen.type == InkPen::Type::Highlighter) != highlights || !area.intersects(seen)) continue;
            for (qsizetype i = 0; i < points.size(); ++i)
                if (lineBounds(points, i, m_unit).intersects(seen))
                    InkPen::draw(*painter, pen, points[std::max<qsizetype>(0, i - 1)].at + shift, points[i].at + shift,
                                 points[i].width * m_unit, points[i].pressure, stroke, InkPen::Surface::Transparent);
        }
    };
    if (!m_faded.isEmpty()) {
        drawInk(m_faded, true);
        drawInk(m_faded, false);
        // Fades it as one, as a stroke's lines overlap.
        painter->setCompositionMode(QPainter::CompositionMode_DestinationIn);
        painter->fillRect(shown.adjusted(-1, -1, 1, 1), QColor(0, 0, 0, fadedInk));
        painter->setCompositionMode(QPainter::CompositionMode_SourceOver);
    }
    drawInk(ink, true);
    QColor highlight = m_inkColor;
    highlight.setAlphaF(0.10f);
    for (const QVariant &target : m_selection) {
        const auto rect = m_bounds.constFind(target.toMap().value("id").toString());
        if (rect != m_bounds.constEnd()) painter->fillRect(*rect, highlight);
    }
    drawStrikes(*painter, m_strikeLines, shown, m_inkColor);
    drawInk(ink, false);
    if (m_selecting)
        for (const InkPath &path : m_samplePaths)
            drawPath(painter, path.points, m_lassoColor, m_unit, true);
    if (rubber) drawBand(*painter, m_samplePaths, 2 * eraserRadius(), shown, m_unit);
    drawOutline(*painter, m_pickedArea, m_lassoColor, m_unit);
}

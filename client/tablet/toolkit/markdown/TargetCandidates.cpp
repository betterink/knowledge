#include "TargetCandidates.h"
#include <QtGui/QPolygonF>
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

using namespace Qt::StringLiterals;

namespace {
// How near a stroke must pass to touch text, in dp.
constexpr qreal reach = 3;
// A body text line in dp, as tall as the next one would be.
constexpr qreal bodyLine = 27;

// Markup and its content; atomic markup cannot be cut anywhere.
struct Frame {
    SourceSpan whole, content;
    bool atomic;
};

QList<Frame> framesIn(const QList<TargetBlock> &blocks) {
    static const QStringList atomic{u"LINK"_s, u"WIKILINK"_s, u"CODE"_s, u"IMAGE"_s, u"FOOTNOTE"_s};
    QList<Frame> frames;
    for (const TargetBlock &block : blocks)
        for (const TargetLabel &label : block.labels)
            for (const QVariant &value : label.layout->frames()) {
                const QVariantMap frame = value.toMap();
                const auto at = [&frame](const QString &key) { return frame.value(key).toLongLong(); };
                frames << Frame{{at(u"start"_s), at(u"end"_s)},
                                {at(u"contentStart"_s), at(u"contentEnd"_s)},
                                atomic.contains(frame.value(u"kind"_s).toString())};
            }
    return frames;
}

// A label's tags, each one link to the parser.
QList<Frame> tagsIn(const InlineLayout &label) {
    QList<Frame> tags;
    for (const InlineLink &link : label.links()) {
        if (!link.href.startsWith("tag:"_L1)) continue;
        const SourceSpan span{label.sourceMap().source(link.start, Affinity::After),
                              label.sourceMap().source(link.end, Affinity::Before)};
        tags << Frame{span, span, true};
    }
    return tags;
}

bool cuts(SourceSpan span, const Frame &frame) {
    const bool apart = span.end <= frame.whole.start || frame.whole.end <= span.start;
    const bool around = span.start <= frame.whole.start && frame.whole.end <= span.end;
    const bool within = !frame.atomic && frame.content.start <= span.start && span.end <= frame.content.end;
    return !apart && !around && !within;
}

bool cutsAny(SourceSpan span, const QList<Frame> &frames) {
    return std::any_of(frames.begin(), frames.end(), [span](const Frame &frame) { return cuts(span, frame); });
}

// The span grown until it cuts no frame.
SourceSpan widened(SourceSpan span, const QList<Frame> &frames) {
    const auto cut =
        std::find_if(frames.begin(), frames.end(), [span](const Frame &frame) { return cuts(span, frame); });
    if (cut == frames.end()) return span;
    return widened({std::min(span.start, cut->whole.start), std::max(span.end, cut->whole.end)}, frames);
}

// A label's source with the markup that opens and closes it.
SourceSpan extent(SourceSpan span, const QList<Frame> &frames) {
    for (const Frame &frame : frames) {
        const bool opens = frame.content.start == span.start && frame.whole.start < span.start;
        const bool closes = frame.content.end == span.end && span.end < frame.whole.end;
        if (opens || closes)
            return extent({opens ? frame.whole.start : span.start, closes ? frame.whole.end : span.end}, frames);
    }
    return span;
}

bool lettered(QStringView text) {
    const QList<uint> points = text.toUcs4();
    return std::any_of(points.begin(), points.end(), [](uint point) { return QChar::isLetterOrNumber(point); });
}

} // namespace

QList<SourceSpan> wordsIn(const InlineLayout &label, const QString &source) {
    const QTextLayout &layout = label.layout();
    const QString text = layout.text();
    QList<SourceSpan> words;
    bool open = false, marked = false;
    for (int at = 0, next = 0; at < text.size(); at = next) {
        next = layout.nextCursorPosition(at);
        const bool letter = lettered(QStringView(text).mid(at, text[at].isHighSurrogate() ? 2 : 1));
        const bool follows = open && letter;
        open = letter;
        if (!letter) continue;
        const SourceSpan unit{label.sourceMap().source(at, Affinity::After),
                              label.sourceMap().source(next, Affinity::Before)};
        const qsizetype last = words.isEmpty() ? 0 : words.last().end;
        const bool marker = QStringView(source).mid(unit.start).startsWith("[^"_L1);
        const bool apart = marker || marked;
        marked = marker;
        // Units of one atomic run share its source.
        if (follows && (unit.start < last || !(apart || lettered(QStringView(source).mid(last, unit.start - last)))))
            words.last().end = unit.end;
        else words << unit;
    }
    return words;
}

namespace {
// A source range's rects, one per line, in content coordinates.
QList<QRectF> painted(const TargetLabel &label, SourceSpan span) {
    QList<QRectF> rects;
    for (const QVariant &rect : label.layout->fragments(span.start, span.end))
        rects << rect.toRectF().translated(label.origin);
    return rects;
}

QList<PaintedWord> wordsOf(const TargetLabel &label, const QString &source, const QList<Frame> &frames) {
    QList<PaintedWord> words;
    for (const SourceSpan span : wordsIn(*label.layout, source))
        words << PaintedWord{span, painted(label, span), !cutsAny(span, frames)};
    return words;
}

// Struck words, joined within ends over markup they wholly strike.
QList<SourceSpan> runsOf(const QList<PaintedWord> &words, const QList<Frame> &frames, SourceSpan ends,
                         const std::function<bool(const PaintedWord &)> &struck) {
    const auto joins = [&](SourceSpan span) {
        return ends.start <= span.start && span.end <= ends.end
               && std::all_of(words.begin(), words.end(), [&](const PaintedWord &word) {
                      return word.span.end <= span.start || span.end <= word.span.start || struck(word);
                  });
    };
    QList<SourceSpan> runs;
    bool open = false;
    for (const PaintedWord &word : words) {
        const bool follows = open;
        open = struck(word);
        if (!open) continue;
        const SourceSpan last = runs.isEmpty() ? word.span : runs.last();
        const SourceSpan joined = widened({last.start, std::max(last.end, word.span.end)}, frames);
        // Words of one atomic run share its source.
        const bool shared = !runs.isEmpty() && word.span.start < last.end;
        if (shared || (follows && joins(joined))) runs.last() = joined;
        else runs << widened(word.span, frames);
    }
    return runs;
}

// A run with the markup it would leave bare.
SourceSpan emptied(SourceSpan run, const QList<Frame> &frames, const QString &source) {
    const auto at = [&source](qsizetype i) { return i < 0 || i >= source.size() ? QChar() : source[i]; };
    const auto blank = [&source](qsizetype from, qsizetype to) {
        return from >= to || QStringView(source).mid(from, to - from).trimmed().isEmpty();
    };
    SourceSpan grown = run;
    while (at(grown.start - 1) == u'#')
        --grown.start;
    if (at(grown.start - 1).isLetterOrNumber() || at(grown.start - 1) == u'\\') grown.start = run.start;
    while (at(grown.end) == u'#')
        ++grown.end;
    while (at(grown.start - 1) == u'~' && at(grown.end) == u'~')
        grown = {grown.start - 1, grown.end + 1};
    for (const Frame &frame : frames)
        if (blank(frame.content.start, grown.start) && blank(grown.end, frame.content.end))
            grown = {std::min(grown.start, frame.whole.start), std::max(grown.end, frame.whole.end)};
    return grown.start == run.start && grown.end == run.end ? run : emptied(grown, frames, source);
}

// A run with the spaces that would detach ~~.
SourceSpan spaced(SourceSpan run, const QList<Frame> &frames, const QString &source) {
    for (const auto &[whole, content, atomic] : frames) {
        if (source[whole.start] != u'~' || run.start < content.start || content.end < run.end) continue;
        SourceSpan grown = run;
        while (run.start == content.start && u" \t"_s.contains(source[grown.end]))
            ++grown.end;
        while (run.end == content.end && u" \t"_s.contains(source[grown.start - 1]))
            --grown.start;
        // Tildes that meet could open a fence.
        if (source[grown.start - 1] != u'~' || source[grown.end] != u'~') run = grown;
    }
    return run;
}

// Whether the segment from a to b meets rect.
bool meets(const QRectF &rect, QPointF a, QPointF b) {
    qreal enter = 0, leave = 1;
    const auto clip = [&](qreal from, qreal delta, qreal low, qreal high) {
        if (delta == 0) return low <= from && from <= high;
        const auto [near, far] = std::minmax({(low - from) / delta, (high - from) / delta});
        enter = std::max(enter, near);
        leave = std::min(leave, far);
        return enter <= leave;
    };
    return clip(a.x(), b.x() - a.x(), rect.left(), rect.right())
           && clip(a.y(), b.y() - a.y(), rect.top(), rect.bottom());
}

bool meets(const QRectF &rect, const QList<QPointF> &stroke) {
    for (qsizetype i = 0; i < stroke.size(); ++i)
        if (meets(rect, stroke[std::max<qsizetype>(0, i - 1)], stroke[i])) return true;
    return false;
}

QPointF gap(const QRectF &a, const QRectF &b) {
    return {std::max({a.left() - b.right(), b.left() - a.right(), 0.0}),
            std::max({a.top() - b.bottom(), b.top() - a.bottom(), 0.0})};
}

// The innermost block level with area, else the vertically nearest.
const TargetBlock &nearest(const QList<TargetBlock> &blocks, const QRectF &area) {
    const auto rank = [&area](const TargetBlock &block) {
        return std::pair(gap(block.rect, area).y(), block.rect.height());
    };
    return *std::min_element(blocks.begin(), blocks.end(),
                             [&](const TargetBlock &a, const TargetBlock &b) { return rank(a) < rank(b); });
}

// Past the indent and quote markers that open a source line.
qsizetype pastPrefix(const QString &source, qsizetype at, qsizetype limit) {
    if (at == 0 || !u"\r\n"_s.contains(source[at - 1])) return at;
    while (at < limit && u" \t>"_s.contains(source[at]))
        ++at;
    return at;
}

// Collects the targets of one call.
struct Finder {
    const QList<QList<QPointF>> &strokes;
    const QList<TargetBlock> &blocks;
    const QString &source;
    const qreal unit;
    const qreal slack = reach * unit;
    const QList<Frame> frames = framesIn(blocks);
    QList<Target> targets = {};

    bool touched(const QRectF &rect) const {
        const QRectF grown = rect.adjusted(-slack, -slack, slack, slack);
        return std::any_of(strokes.begin(), strokes.end(),
                           [&grown](const QList<QPointF> &stroke) { return meets(grown, stroke); });
    }
    void add(const TargetBlock &block, TargetKind kind, SourceSpan span, const QList<QRectF> &bounds) {
        targets << Target{block.id, kind, span, bounds, !cutsAny(span, frames)};
    }

    void addBlocks(const QList<QPointF> &stroke) {
        QList<const TargetBlock *> hit;
        for (const TargetBlock &block : blocks)
            if (meets(block.rect, stroke)) hit << &block;
        if (hit.isEmpty()) hit << &nearest(blocks, QPolygonF(stroke).boundingRect());
        for (const TargetBlock *block : hit)
            if (block->span.start < block->span.end) add(*block, TargetKind::Block, block->span, {block->rect});
    }

    // The two caret offsets nearest a stroke's end.
    void addGaps(QPointF point) {
        const QRectF at(point, QSizeF());
        const QRectF host = nearest(blocks, at).rect;
        const TargetBlock *owner = nullptr;
        const TargetLabel *label = nullptr;
        qreal best = std::numeric_limits<qreal>::infinity();
        for (const TargetBlock &block : blocks) {
            if (!host.contains(block.rect)) continue;
            for (const TargetLabel &candidate : block.labels) {
                const QPointF away = gap({candidate.origin, candidate.layout->size()}, at);
                const qreal distance = std::hypot(away.x(), away.y());
                if (distance >= best) continue;
                best = distance;
                owner = &block;
                label = &candidate;
            }
        }
        if (!label || !label->layout->span()) return;
        const SourceSpan ends = extent(*label->layout->span(), frames);
        QList<qsizetype> offsets;
        for (const Caret &caret : label->layout->caretsNear(point - label->origin)) {
            const qsizetype after = caret.after < 0 ? ends.end : caret.after;
            const qsizetype before = pastPrefix(source, caret.before < 0 ? ends.start : caret.before, after);
            for (const qsizetype offset : {before, after}) {
                // Inside an atomic run, before follows after.
                if (before > after || offsets.contains(offset) || offsets.size() == 2) continue;
                offsets << offset;
                add(*owner, TargetKind::Gap, {offset, offset}, {caret.edge.translated(label->origin)});
            }
        }
    }

    // The note's end, for ink that reaches below the page.
    void addEnd(const QRectF &page) {
        const bool below = std::any_of(strokes.begin(), strokes.end(), [&page](const QList<QPointF> &stroke) {
            return !stroke.isEmpty() && QPolygonF(stroke).boundingRect().center().y() > page.bottom();
        });
        if (page.isNull() || below)
            targets << Target{{},
                              TargetKind::Gap,
                              {source.size(), source.size()},
                              {{page.bottomLeft(), QSizeF(0, bodyLine * unit)}},
                              true};
    }

    // A span that cuts markup, grown to whole markup in its label.
    void addWhole(const TargetBlock &block, const TargetLabel &label, SourceSpan cut) {
        const SourceSpan whole = widened(cut, frames), ends = extent(*label.layout->span(), frames);
        const bool grown = whole.start < cut.start || cut.end < whole.end;
        if (grown && ends.start <= whole.start && whole.end <= ends.end)
            add(block, TargetKind::Range, whole, painted(label, whole));
    }

    // Each touched word, and the longest run of them.
    void addText(const TargetBlock &block, const TargetLabel &label) {
        const QList<PaintedWord> words = wordsOf(label, source, frames);
        qsizetype from = 0, first = 0, count = 0;
        for (qsizetype i = 0; i < words.size(); ++i) {
            const auto &[span, bounds, safe] = words[i];
            if (std::none_of(bounds.begin(), bounds.end(), [this](const QRectF &rect) { return touched(rect); })) {
                from = i + 1;
                continue;
            }
            targets << Target{block.id, TargetKind::Word, span, bounds, safe};
            addWhole(block, label, span);
            if (i + 1 - from <= count) continue;
            first = from;
            count = i + 1 - from;
        }
        if (count > 1) addRanges(block, label, words.mid(first, count));
    }

    // The run with either end trimmed, raw and grown to whole markup.
    void addRanges(const TargetBlock &block, const TargetLabel &label, const QList<PaintedWord> &run) {
        for (const auto &[skip, drop] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{0, 1}, std::pair{1, 1}}) {
            if (run.size() - skip - drop < 2) continue;
            const SourceSpan raw{run[skip].span.start, run[run.size() - 1 - drop].span.end};
            add(block, TargetKind::Range, raw, painted(label, raw));
            addWhole(block, label, raw);
        }
    }
};
} // namespace

QList<PaintedWord> paintedWords(const TargetBlock &block, const QList<TargetBlock> &blocks, const QString &source) {
    const QList<Frame> frames = framesIn(blocks);
    QList<PaintedWord> words;
    for (const TargetLabel &label : block.labels)
        words << wordsOf(label, source, frames);
    // Words of one atomic run share its span.
    const auto same = [](const PaintedWord &a, const PaintedWord &b) {
        return a.span.start == b.span.start && a.span.end == b.span.end;
    };
    words.erase(std::unique(words.begin(), words.end(), same), words.end());
    return words;
}

QList<SourceSpan> strikeRanges(const TargetBlock &block, const QList<TargetBlock> &blocks, const QString &source,
                               const std::function<bool(const PaintedWord &)> &chosen) {
    const QList<Frame> frames = framesIn(blocks);
    QList<SourceSpan> ranges;
    for (const TargetLabel &label : block.labels) {
        const QList<PaintedWord> words = wordsOf(label, source, frames);
        if (words.isEmpty()) continue;
        const QList<Frame> tags = tagsIn(*label.layout);
        // One chosen word strikes its whole tag.
        const auto tagged = [&](SourceSpan tag) {
            return std::any_of(words.begin(), words.end(), [&](const PaintedWord &word) {
                return tag.start < word.span.start && word.span.end <= tag.end && chosen(word);
            });
        };
        const auto struck = [&](const PaintedWord &word) {
            return word.safe && (chosen(word) || tagged(widened(word.span, tags)));
        };
        const SourceSpan whole = extent(*label.layout->span(), frames);
        if (std::all_of(words.begin(), words.end(), struck) && !cutsAny(whole, frames)) ranges << whole;
        else
            for (const SourceSpan run : runsOf(words, frames + tags, whole, struck))
                ranges << spaced(emptied(run, frames, source), frames, source);
    }
    return ranges;
}

QList<Target> targetsUnder(const QList<QList<QPointF>> &strokes, const QList<TargetBlock> &blocks, const QRectF &page,
                           const QString &source, qreal unit) {
    Finder finder{strokes, blocks, source, unit};
    finder.addEnd(page); // First, as a block may end there too.
    for (const QList<QPointF> &stroke : strokes) {
        if (stroke.isEmpty() || blocks.isEmpty()) continue;
        finder.addBlocks(stroke);
        finder.addGaps(stroke.first());
        finder.addGaps(stroke.last());
    }
    for (const TargetBlock &block : blocks) {
        if (block.box && finder.touched(block.box->rect))
            finder.add(block, TargetKind::TaskBox, block.box->marker, {block.box->rect});
        for (const TargetLabel &label : block.labels)
            if (finder.touched({label.origin, label.layout->size()})) finder.addText(block, label);
    }
    QList<Target> &targets = finder.targets;
    const auto key = [](const Target &target) { return std::tuple(target.kind, target.span.start, target.span.end); };
    std::stable_sort(targets.begin(), targets.end(), [&](const Target &a, const Target &b) { return key(a) < key(b); });
    targets.erase(
        std::unique(targets.begin(), targets.end(), [&](const Target &a, const Target &b) { return key(a) == key(b); }),
        targets.end());
    return targets;
}

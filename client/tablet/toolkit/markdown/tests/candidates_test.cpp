#include "InkDesign.h"
#include "InkMarkdown.h"
#include "TargetCandidates.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTextBoundaryFinder>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

using Strokes = QList<QList<QPointF>>;

namespace {
qint64 calls = 0, counted = 0, most = 0, slowest = 0, spent = 0;

struct Page {
    QString source;
    QList<TargetBlock> blocks;
};

void collect(const QQuickItem *item, const QQuickItem *content, qsizetype owner, QList<TargetBlock> &blocks) {
    for (QQuickItem *child : item->childItems()) {
        if (!child->isVisible()) continue;
        const QVariantMap block = child->property("block").toMap();
        const QRectF rect = child->mapRectToItem(content, QRectF(QPointF(), child->size()));
        qsizetype at = owner;
        if (child->property("content").isValid()) {
            at = blocks.size();
            const SourceSpan span{block.value("start").toLongLong(), block.value("end").toLongLong()};
            blocks << TargetBlock{block.value("id").toString(), span, rect, {}, std::nullopt};
        }
        const auto *box = child->property("checkbox").value<QQuickItem *>();
        const QVariantMap marker = block.value("marker").toMap();
        if (box && !marker.isEmpty())
            blocks[at].box = TaskBox{{marker.value("start").toLongLong(), marker.value("end").toLongLong()},
                                     box->mapRectToItem(content, QRectF(QPointF(), box->size()))};
        if (const auto *label = qobject_cast<const InlineLayout *>(child))
            blocks[at].labels << TargetLabel{label, rect.topLeft()};
        collect(child, content, at, blocks);
    }
}

Page lay(QQuickItem *view, const QString &source, qreal width) {
    view->setProperty("source", "");
    view->setWidth(width);
    view->setProperty("source", source);
    QMetaObject::invokeMethod(view, "forceLayout");
    Page page{source, {}};
    collect(view, view->property("contentItem").value<QQuickItem *>(), -1, page.blocks);
    return page;
}

// Whether span lies in source and splits no grapheme.
bool sliced(const Page &page, SourceSpan span) {
    if (span.start < 0 || span.end < span.start || span.end > page.source.size()) return false;
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, page.source);
    for (const qsizetype offset : {span.start, span.end}) {
        graphemes.setPosition(offset);
        if (offset > 0 && !graphemes.isAtBoundary()) return false;
    }
    return true;
}

// ConversionValidation.kt rules, plus whole graphemes and bounds.
bool valid(const Page &page, const Target &target) {
    if (!sliced(page, target.span)) return false;
    const auto [start, end] = target.span;
    const QString slice = page.source.mid(start, end - start);
    return (start == end) == (target.kind == TargetKind::Gap) && !target.bounds.isEmpty()
           && (!target.blockId.isEmpty() || (target.kind == TargetKind::Gap && end == page.source.size()))
           && (target.kind != TargetKind::TaskBox || QStringList{"[ ]", "[x]", "[X]"}.contains(slice));
}

QRectF extentOf(const Page &page) {
    QRectF extent;
    for (const TargetBlock &block : page.blocks)
        extent |= block.rect;
    return extent;
}

QList<Target> under(const Page &page, const Strokes &strokes) {
    const QRectF extent = extentOf(page);
    QElapsedTimer timer;
    timer.start();
    const QList<Target> targets = targetsUnder(strokes, page.blocks, extent, page.source, 1);
    const qint64 elapsed = timer.nsecsElapsed();
    ++calls;
    counted += targets.size();
    most = std::max(most, qint64(targets.size()));
    spent += elapsed;
    slowest = std::max(slowest, elapsed);
    for (const Target &target : targets)
        check(valid(page, target),
              QString("target %1-%2 of %3").arg(target.span.start).arg(target.span.end).arg(page.source));
    return targets;
}

// The kind's spans in order; ! marks an unsafe one.
QString spans(const QList<Target> &targets, TargetKind kind) {
    QStringList out;
    for (const Target &target : targets)
        if (target.kind == kind)
            out << QString("%1-%2%3").arg(target.span.start).arg(target.span.end).arg(target.safe ? "" : "!");
    return out.join(' ');
}

// One stroke per painted line of [start, end), along its middle.
Strokes strike(const Page &page, qsizetype start, qsizetype end, qreal jitter = 0) {
    Strokes strokes;
    int seed = 0;
    const auto wobble = [&] { return jitter * std::sin(++seed * 12.9898); };
    for (const TargetBlock &block : page.blocks)
        for (const TargetLabel &label : block.labels) {
            const std::optional<SourceSpan> span = label.layout->span();
            if (!span || start < span->start || end > span->end) continue;
            for (const QVariant &value : label.layout->fragments(start, end)) {
                const QRectF rect = value.toRectF().translated(label.origin);
                strokes << QList<QPointF>();
                for (qreal along = 0; along <= 1; along += 0.125)
                    strokes.last() << QPointF(rect.left() + rect.width() * along + wobble(),
                                              rect.center().y() + wobble());
            }
        }
    return strokes;
}

// Each word's span, then its bounds; ! marks an unsafe one.
template <typename Word> QString described(const Word &word) {
    QString out = QString("%1-%2%3").arg(word.span.start).arg(word.span.end).arg(word.safe ? "" : "!");
    for (const QRectF &rect : word.bounds)
        out += QString(" %1,%2,%3,%4").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height());
    return out;
}

// Striking every line targets exactly each block's painted words.
void checkPainted(const Page &page) {
    Strokes strokes;
    for (const TargetBlock &block : page.blocks)
        for (const TargetLabel &label : block.labels)
            if (const std::optional<SourceSpan> span = label.layout->span())
                strokes << strike(page, span->start, span->end);
    const QList<Target> targets = targetsUnder(strokes, page.blocks, extentOf(page), page.source, 1);
    for (const TargetBlock &block : page.blocks) {
        QStringList struck, words;
        for (const Target &target : targets)
            if (target.kind == TargetKind::Word && target.blockId == block.id) struck << described(target);
        for (const PaintedWord &word : paintedWords(block, page.blocks, page.source))
            words << described(word);
        check(struck == words,
              QString("%1 paints %2 but strikes %3").arg(page.source, words.join("; "), struck.join("; ")));
    }
}

// Striking [start, end) of source yields exactly these spans.
struct Case {
    QString source;
    qsizetype start, end;
    QString words, ranges;
    QString gaps = {}; // Checked when set.
};

const QString friday = "Ship **Friday**, review Friday.", link = "see [[Page|the alias]] now";
const QList<Case> cases{
    {friday, 7, 13, "7-13", "", "5-5 7-7 13-13 15-15"},
    {friday, 24, 30, "24-30", ""},
    {friday, 17, 30, "17-23 24-30", "17-30"},
    {friday, 7, 23, "7-13 17-23", "5-23 7-23!"},
    {friday, 7, 30, "7-13 17-23 24-30", "5-23 5-30 7-23! 7-30! 17-30"},
    {friday, 0, 30, "0-4 7-13 17-23 24-30", "0-23 0-30 5-23 5-30 7-23! 7-30!"},
    {"**one two** three", 2, 9, "2-5 6-9", "2-9", "0-0 2-2 9-9 11-11"},
    {link, 11, 20, "11-14! 15-20!", "4-22 11-20!", "4-4 11-11! 20-20! 22-22"},
    {link, 15, 26, "15-20! 23-26", "4-22 4-26 15-26!"},
    {"[[Page]]", 2, 6, "2-6!", "0-8", "0-0 2-2! 6-6! 8-8"},
    {"`let x` y", 1, 6, "1-4! 5-6!", "0-7 1-6!"},
    // Hidden destinations split words; other markup and entities do not.
    {"[web](https://x.org)s pre[[Dest|alias]]", 1, 37, "1-4! 20-21 22-25 32-37!",
     "0-20 0-25 0-39 1-25! 1-37! 20-25 20-37! 20-39 25-39"},
    {"fo**o** x", 0, 5, "0-5!", "0-7"},
    {"caf&#233;s x", 0, 10, "0-10", ""},
    {"snake\\_case x", 0, 11, "0-5 7-11", "0-11"},
    {QString::fromUtf8("😀 cafe\u0301 x"), 3, 8, "3-8", ""},
    {"---\r\nt: x\r\n---\r\none\r\ntwo", 16, 24, "16-19 21-24", "16-24"},
    // A quoted line's text starts after its marker.
    {"> one\n> two", 8, 11, "8-11", "", "5-5 8-8 10-10 11-11"},
    // Carets skip the inside of an atomic run.
    {"W[](iWWWWW)", 0, 1, "0-11", "", "0-0 1-1"},
    // A footnote marker is a word of its own.
    {"by ==pause==[^1] and\n\n[^1]: x", 5, 16, "5-10 12-16", "3-16 5-16!", "3-3 5-5 10-10 16-16"},
    {"pre[^1]fix\n\n[^1]: x", 0, 10, "0-3 3-7 7-10", "0-7 0-10 3-10"},
    // A callout title's markup cuts its body.
    {"> [!note] **a b\n> c** d e", 18, 23, "18-19 22-23", "18-23!"},
};

void checkCases(QQuickItem *view, qreal width) {
    for (const Case &want : cases) {
        const Page page = lay(view, want.source, width);
        const QList<Target> targets = under(page, strike(page, want.start, want.end));
        const QString words = spans(targets, TargetKind::Word), ranges = spans(targets, TargetKind::Range),
                      gaps = spans(targets, TargetKind::Gap);
        check(words == want.words && ranges == want.ranges && (want.gaps.isEmpty() || gaps == want.gaps),
              QString("%1 at %2 gave %3 | %4 | %5").arg(want.source).arg(width).arg(words, ranges, gaps));
        checkPainted(page);
    }
}

// The painted words of every block; ! marks an unsafe one.
QString painted(const Page &page) {
    QStringList out;
    for (const TargetBlock &block : page.blocks)
        for (const PaintedWord &word : paintedWords(block, page.blocks, page.source))
            out << QString("%1-%2%3").arg(word.span.start).arg(word.span.end).arg(word.safe ? "" : "!");
    return out.join(' ');
}

void checkWords(QQuickItem *view) {
    const QList<std::pair<QString, QString>> wants{
        {"Two words.", "0-3 4-9"},
        {friday, "0-4 7-13 17-23 24-30"},
        {"fo**o** x", "0-5! 8-9"},
        {"pre[^1]fix\n\n[^1]: x", "0-3 3-7 7-10 18-19"},
        {"[[Page]]s pre[web](u) x", "2-9! 10-17! 22-23"},
        {"[](<my page>) x", "0-13 14-15"},
        {"[](<my page>)s", "0-13 0-14"},
        {"| a b | c |\n|---|---|\n| d | e |", "2-3 4-5 8-9 24-25 28-29"},
        // The title's markup closes inside the body's word.
        {"> [!note] **a b\n> c**d e", "12-13 14-15 18-22! 23-24"},
        {"```\nlet x\n```", ""},
    };
    for (const auto &[source, words] : wants) {
        const Page page = lay(view, source, 600);
        check(painted(page) == words, source + " paints " + painted(page));
        checkPainted(page);
    }
    const Page page = lay(view, "Pneumonoultramicroscopicsilicovolcanoconiosis", 308);
    const QList<PaintedWord> words = paintedWords(page.blocks.first(), page.blocks, page.source);
    check(words.size() == 1 && words.first().bounds.size() == 2
              && words.first().bounds[0].bottom() <= words.first().bounds[1].top(),
          "a word over two lines has two bounds");
}

// Choosing the words with these slices strikes these slices.
struct Strike {
    QString source;
    QStringList words; // Empty chooses every word.
    QStringList ranges;
};

const QList<Strike> strikes{
    {"one, two three.", {"two", "three"}, {"two three"}},
    {"one, two three.", {"one", "two"}, {"one, two"}},
    {"one two three", {"one", "three"}, {"one", "three"}},
    // Markup ends a run unless the run holds all of it.
    {"a **b c** d", {"a", "b"}, {"a", "b"}},
    {"a **b c** d", {"b", "c"}, {"**b c**"}},
    {"a *b c* d", {"b", "c"}, {"*b c*"}},
    {"a **~~b~~** d", {"b"}, {"**~~b~~**"}},
    {"a **b c** d", {"a", "b", "c"}, {"a **b c**"}},
    {"a **b c** d", {"b", "c", "d"}, {"**b c** d"}},
    {"see this **Friday**", {"this", "Friday"}, {"this **Friday**"}},
    {"x a, **b c**, d e", {"a", "b", "c", "d"}, {"a, **b c**, d"}},
    {"x a **b [[Page]]** c", {"a", "b", "c"}, {"a", "b", "c"}},
    // Nested markup joins from the inside out.
    {"a ***b** c* d", {"a", "b"}, {"a", "**b**"}},
    {"a ***b** c* d", {"b", "c"}, {"***b** c*"}},
    {"a ***b** c* d", {"c", "d"}, {"c", "d"}},
    {"a ***b** c* d", {"a", "b", "c"}, {"a ***b** c*"}},
    {"a ***b** c* d", {"b", "c", "d"}, {"***b** c* d"}},
    {"a **b *c d* e** f", {"a", "b", "c", "d"}, {"a", "b *c d*"}},
    {"a **b *c d* e** f", {"c", "d", "e", "f"}, {"*c d* e", "f"}},
    {"a **b *c d* e** f", {"a", "b", "c", "d", "e"}, {"a **b *c d* e**"}},
    {"a **!** b c", {"a", "b"}, {"a **!** b"}},
    {"> [!note] **a b\n> c** d e", {}, {"a b", "c", "d e"}},
    // Part of a strikethrough takes the space beside its marker.
    {"~~old~~ keep this", {"old"}, {"~~old~~"}},
    {"a ~~b c d~~ e", {"b", "c", "d"}, {"~~b c d~~"}},
    {"a ~~b c d~~ e", {"b"}, {"b "}},
    {"a ~~b c d~~ e", {"c"}, {"c"}},
    {"a ~~b c d~~ e", {"b", "d"}, {"b ", " d"}},
    {"~~**b** c~~ d", {"b"}, {"**b** "}},
    {"~~old ~~ keep this", {"old"}, {"~~old ~~"}},
    // Tildes against a letter are text, and still go.
    {"~~old~~new text", {"old"}, {"~~old~~"}},
    {"~~a ~~b~~ c~~ d", {"a"}, {"a"}},
    // A tag goes whole, and no # stays bare.
    {"#todo call bob", {"todo"}, {"#todo"}},
    {"#todo call bob", {"todo", "call"}, {"#todo call"}},
    {"call #todo bob", {"todo"}, {"#todo"}},
    {"call bob #todo", {"todo"}, {"#todo"}},
    {"#area/work call", {"area", "work"}, {"#area/work"}},
    {"#area/work call", {"area"}, {"#area/work"}},
    {"call #area/work bob", {"call", "work"}, {"call #area/work"}},
    {"#a/b/c d", {"a", "c"}, {"#a/b/c"}},
    {"#area/ call", {"area"}, {"#area/"}},
    {"**#todo** call", {"todo"}, {"**#todo**"}},
    {"#1 call bob", {"1"}, {"#1"}},
    {"##two call", {"two"}, {"##two"}},
    {"#**b** call", {"b"}, {"#**b**"}},
    {"C#1 call", {"1"}, {"1"}},
    {"C# code", {"C"}, {"C#"}},
    {"\\#1 call", {"1"}, {"1"}},
    // Unsafe words stay and end a run.
    {"one [[Page]] two.", {}, {"one", "two"}},
    {"fo**o** x y", {"fo**o", "x"}, {"x"}},
    // Every word takes the label's whole source.
    {"(**one** two, *three*!)", {}, {"(**one** two, *three*!)"}},
    {"**one two**", {}, {"**one two**"}},
    {"# One two!", {}, {"One two!"}},
    {"- one two!\n- three", {"one", "two"}, {"one two!"}},
    {"- [ ] one two!", {}, {"one two!"}},
    {"| a b! | c |\n|---|---|\n| d | e |", {"a", "b"}, {"a b!"}},
    // Words of one atomic run share its source.
    {"[](<my page>)s x", {"[](<my page>)", "[](<my page>)s"}, {"[](<my page>)s"}},
    {"x[](<my big page>)s y", {"x[](<my big page>)", "[](<my big page>)s"}, {"x[](<my big page>)s"}},
    {QString::fromUtf8("😀 one 😀"), {}, {QString::fromUtf8("😀 one 😀")}},
    {QString::fromUtf8("😀 !"), {}, {}},
    {"```\nlet x\n```", {}, {}},
};

void checkStrikes(QQuickItem *view) {
    for (const Strike &want : strikes) {
        const Page page = lay(view, want.source, 600);
        const auto slice = [&page](SourceSpan span) { return page.source.mid(span.start, span.end - span.start); };
        const auto chosen = [&](const PaintedWord &word) {
            return want.words.isEmpty() || want.words.contains(slice(word.span));
        };
        QStringList ranges;
        for (const TargetBlock &block : page.blocks)
            for (const SourceSpan range : strikeRanges(block, page.blocks, page.source, chosen))
                ranges << slice(range);
        check(ranges == want.ranges, want.source + " strikes " + ranges.join(" | "));
    }
}

// Whether deleting range leaves part of some markup.
bool breaks(const Page &page, SourceSpan range) {
    const auto taken = [range](qsizetype from, qsizetype to) {
        return std::max<qsizetype>(0, std::min(range.end, to) - std::max(range.start, from));
    };
    for (const TargetBlock &block : page.blocks)
        for (const TargetLabel &label : block.labels)
            for (const QVariant &value : label.layout->frames()) {
                const QVariantMap frame = value.toMap();
                const auto at = [&frame](const QString &key) { return qsizetype(frame[key].toLongLong()); };
                const qsizetype start = at("start"), end = at("end"), whole = taken(start, end);
                const bool mark = QStringList{"STRONG", "EMPHASIS", "STRIKE", "HIGHLIGHT"}.contains(frame["kind"]);
                const qsizetype part = mark ? taken(start, at("contentStart")) + taken(at("contentEnd"), end) : whole;
                if (part > 0 && whole < end - start) return true;
            }
    return false;
}

// Choosing every step-th word, or the rest, strikes exactly those.
void checkStruck(const Page &page, const TargetBlock &block, int step, bool rest) {
    const QList<PaintedWord> words = paintedWords(block, page.blocks, page.source);
    QSet<qsizetype> picked;
    for (qsizetype i = 0; i < words.size(); ++i)
        if ((i % step == 0) != rest) picked << words[i].span.start;
    const auto chosen = [&picked](const PaintedWord &word) { return picked.contains(word.span.start); };
    const QList<SourceSpan> ranges = strikeRanges(block, page.blocks, page.source, chosen);
    qsizetype last = 0;
    for (const SourceSpan range : ranges) {
        check(last <= range.start && range.start < range.end && sliced(page, range) && !breaks(page, range),
              QString("range %1-%2 of %3").arg(range.start).arg(range.end).arg(page.source));
        last = range.end;
    }
    for (const PaintedWord &word : words) {
        const bool hit = std::any_of(ranges.begin(), ranges.end(), [&word](SourceSpan range) {
            return range.start < word.span.end && word.span.start < range.end;
        });
        check(hit == (word.safe && chosen(word)),
              QString("word %1 by %2 of %3").arg(word.span.start).arg(step).arg(page.source));
    }
}

void checkCoverage(QQuickItem *view, const QStringList &sources) {
    for (const qreal width : {600.0, 308.0})
        for (const QString &source : sources) {
            const Page page = lay(view, source, width);
            for (const TargetBlock &block : page.blocks)
                for (const auto &[step, rest] : {std::pair{1, false}, std::pair{2, false}, std::pair{5, true}})
                    checkStruck(page, block, step, rest);
        }
}

// Every kind of label carries the frames that widen its ranges.
void checkFrames(QQuickItem *view) {
    for (const QString prefix : {"", "# ", "- ", "- [ ] ", "> [!note] ", "| a |\n|---|\n| "}) {
        const Page page = lay(view, prefix + "**one two** three", 600);
        const qsizetype at = prefix.size();
        const QString ranges = spans(under(page, strike(page, at + 6, at + 17)), TargetKind::Range);
        check(ranges == QString("%1-%3 %2-%3!").arg(at).arg(at + 6).arg(at + 17), prefix + " widens: " + ranges);
    }
}

void checkWraps(QQuickItem *view) {
    Page page = lay(view, friday, 153);
    check(strike(page, 17, 30).size() == 2, "review Friday wraps");
    page = lay(view, "Pneumonoultramicroscopicsilicovolcanoconiosis", 153);
    const Strokes strokes = strike(page, 0, 45);
    const QList<Target> targets = under(page, {strokes.last()});
    check(strokes.size() > 1 && spans(targets, TargetKind::Word) == "0-45"
              && targets.first().bounds.size() == strokes.size(),
          "a wrapped word has a bound per line");
}

void checkRuns(QQuickItem *view) {
    Page page = lay(view, "a b c d e f", 600);
    check(spans(under(page, strike(page, 0, 3) + strike(page, 6, 11)), TargetKind::Range) == "6-9 6-11 8-11",
          "only the longest run makes ranges");
    page = lay(view, "| a b | c d |\n|---|---|\n| e | f |", 600);
    const QList<Target> targets = under(page, {strike(page, 2, 5).first() + strike(page, 8, 11).first()});
    check(spans(targets, TargetKind::Word) == "2-3 4-5 8-9 10-11" && spans(targets, TargetKind::Range) == "2-5 8-11",
          "a stroke over two cells makes no range across the pipe");
}

// Targets of a tick over source's last checkbox.
QString ticked(QQuickItem *view, const QString &source) {
    const Page page = lay(view, source, 600);
    const QPointF box = page.blocks.last().labels.first().origin - QPointF(24, 0);
    return spans(under(page, {{box, box + QPointF(12, 24)}}), TargetKind::TaskBox);
}

void checkSparse(QQuickItem *view) {
    const Page page = lay(view, friday + "\n\nLast [[one]]\n\n- -", 600);
    const QPointF middle = strike(page, 24, 30).first().at(4), half(0, 40);
    check(spans(under(page, {{middle - half, middle + half}}), TargetKind::Word) == "24-30",
          "a segment crosses a word between its samples");
    const QPointF space = (strike(page, 17, 23).first().last() + strike(page, 24, 30).first().first()) / 2;
    check(spans(under(page, {{space}}), TargetKind::Word) == "17-23 24-30", "a boundary keeps both words");
    const QPointF below = page.blocks.last().rect.bottomRight() + QPointF(0, 300);
    check(spans(under(page, {{below}}), TargetKind::Block).isEmpty(), "an empty block is no target");
}

void checkEmptySpace(QQuickItem *view) {
    const Page page = lay(view, friday + "\n\nLast [[one]]", 600);
    const QPointF below = page.blocks.last().rect.bottomRight() + QPointF(-50, 300);
    const QList<Target> targets = under(page, {{below, below + QPointF(20, 5)}});
    check(spans(targets, TargetKind::Word).isEmpty() && spans(targets, TargetKind::Block) == "33-45"
              && spans(targets, TargetKind::Gap) == "43-43! 45-45",
          "ink below the page inserts after its last block");
}

// Ink below any last block, or on an empty note, reaches the note's end.
void checkNoteEnd(QQuickItem *view) {
    const auto ends = [](const QList<Target> &targets, const Page &page) {
        return std::count_if(targets.begin(), targets.end(), [&page](const Target &target) {
            return target.blockId.isEmpty() && target.bounds.first().top() == extentOf(page).bottom()
                   && target.bounds.first().height() > 0;
        });
    };
    for (const QString source :
         {"", "\n", "---\nt: x\n---\n", "a", "a\n", "- a", "- a\n", "- a\n  - b\n", "> q\n", "---\n",
          "```\ncode\n```\n", "| a |\n|---|\n| b |\n", "> [!note] t\n> b\n", "![[photo.png]]\n"}) {
        const Page page = lay(view, source, 600);
        const QPointF below(40, extentOf(page).bottom() + 200);
        check(ends(under(page, {{below, below + QPointF(60, 5)}}), page) == 1,
              "ink below reaches the end of " + source);
    }
    const Page page = lay(view, "one\n\ntwo\n", 600);
    check(ends(under(page, strike(page, 0, 3)), page) == 0, "ink on a block does not reach the note's end");
}

// A jittered strike over each painted word targets that word.
void checkRecall(QQuickItem *view, const QStringList &sources) {
    static const QRegularExpression painted(R"([\p{L}\p{N}][\p{L}\p{M}\p{N}]*)",
                                            QRegularExpression::UseUnicodePropertiesOption);
    qint64 words = 0, found = 0;
    calls = counted = most = slowest = spent = 0;
    for (const qreal width : {600.0, 308.0, 153.0})
        for (const QString &source : sources) {
            const Page page = lay(view, source, width);
            checkPainted(page);
            for (const TargetBlock &block : page.blocks)
                for (const TargetLabel &label : block.labels) {
                    const SourceMap &map = label.layout->sourceMap();
                    for (const QRegularExpressionMatch &word : painted.globalMatch(label.layout->layout().text())) {
                        const qsizetype start = map.source(int(word.capturedStart()), Affinity::After),
                                        end = map.source(int(word.capturedEnd()), Affinity::Before);
                        const QList<Target> targets = under(page, strike(page, start, end, 3));
                        ++words;
                        const bool hit = std::any_of(targets.begin(), targets.end(), [&](const Target &target) {
                            return target.kind == TargetKind::Word && target.span.start == start
                                   && target.span.end == end;
                        });
                        found += hit;
                        check(hit, QString("%1 at %2 in %3").arg(word.captured()).arg(width).arg(source));
                    }
                }
        }
    std::printf("recall %lld of %lld words; targets mean %.1f max %lld; per call mean %.3f ms max %.3f ms\n", found,
                words, double(counted) / calls, most, spent / 1e6 / calls, slowest / 1e6);
}
} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    InkMarkdown::install();
    QFile reference(FIXTURES "/reference.md");
    if (!reference.open(QIODevice::ReadOnly)) return 2;
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import Ink.Markdown\nMarkdownView { height: 100000 }", QUrl());
    const std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem *>(component.create()));
    if (!view) return 3;
    checkCases(view.get(), 600);
    checkCases(view.get(), 153);
    checkWords(view.get());
    checkStrikes(view.get());
    checkFrames(view.get());
    checkWraps(view.get());
    checkRuns(view.get());
    checkSparse(view.get());
    checkEmptySpace(view.get());
    checkNoteEnd(view.get());
    check(ticked(view.get(), "- [ ] buy milk") == "2-5" && ticked(view.get(), "> - [x] done") == "4-7",
          "a tick over the box targets its marker");
    check(ticked(view.get(), "- [ ]").isEmpty(), "a bare box has no marker to target");
    const QString prose = QString("Every **word** of [[Long page|this long]] page, `code` too. ").repeated(60);
    const QStringList sources{
        QString::fromUtf8(reference.readAll()), prose,
        "> [!tip] **T\\*tle** x\r\n> body &amp; &#233;t&#233; *a **b***\r\n> - [ ] ~~x~~ ==y== z",
        QString::fromUtf8(
            "👨‍👩‍👧🇫🇷 ạ̈x नमस्ते مرحبا 漢字 𝒜𝒷 [](https://z.org) "
            "&unknown; "
            "x<br>y  \nz")};
    checkRecall(view.get(), sources);
    checkCoverage(view.get(), sources);
    std::printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}

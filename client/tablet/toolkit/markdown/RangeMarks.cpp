#include "RangeMarks.h"
#include "TargetCandidates.h"
#include <QtCore/QSet>
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

using namespace Qt::StringLiterals;

namespace {
// A laid-out block with only its own labels.
struct Block {
    const QQuickItem *item;
    SourceSpan span;
    QList<const InlineLayout *> labels = {};
    bool nests = false; // Whether other blocks draw what it holds.
};

// Where a mark draws; a block without text is one line.
struct Line {
    QRectF rect;
    bool text;
};

SourceSpan spanOf(const QVariantMap &map) {
    return {map.value(u"start"_s).toLongLong(), map.value(u"end"_s).toLongLong()};
}

// Adds each block in item, before those it holds; owner is the block item is in.
void addBlocks(const QQuickItem *item, qsizetype owner, QList<Block> &blocks) {
    for (const QQuickItem *child : item->childItems()) {
        qsizetype drawn = owner;
        if (child->metaObject()->indexOfProperty("block") >= 0) {
            if (owner >= 0) blocks[owner].nests = true;
            drawn = blocks.size();
            blocks << Block{child, spanOf(child->property("block").toMap())};
        }
        const auto *label = qobject_cast<const InlineLayout *>(child);
        if (label && label->span() && drawn >= 0) blocks[drawn].labels << label;
        addBlocks(child, drawn, blocks);
    }
}

QList<Line> textLines(const InlineLayout *label, SourceSpan span, const QQuickItem *view) {
    QList<Line> lines;
    for (const QVariant &fragment : label->fragments(span.start, span.end))
        if (const QRectF rect = fragment.toRectF(); rect.width() > 0)
            lines << Line{label->mapRectToItem(view, rect), true};
    return lines;
}

Line whole(const Block &block, const QQuickItem *view) {
    return {block.item->mapRectToItem(view, {{}, block.item->size()}), false};
}

// Whether no block, loaded or not, is at span or before it.
bool isAbove(SourceSpan span, const QList<int> &starts) {
    // An insertion above the first block is beside it.
    return starts.isEmpty() || (span.start < span.end && span.end <= starts.first());
}

// The laid-out block a span without text belongs to; blocks and starts are in source order.
const Block *hostOf(SourceSpan span, const QList<Block> &blocks, const QList<int> &starts) {
    const auto next = std::upper_bound(starts.begin(), starts.end(), span.start);
    const qsizetype from = next == starts.begin() ? *next : *std::prev(next);
    auto host = std::find_if(blocks.rbegin(), blocks.rend(),
                             [&](const Block &block) { return block.span.start <= std::max(from, span.start); });
    if (host == blocks.rend() || host->span.start < from) return nullptr;
    // A quote has no text of its own; the next block is in it.
    while (host != blocks.rbegin() && host->nests && host->labels.isEmpty())
        --host;
    return &*host;
}

// The lines of the last word before offset, else of the first after it.
QList<Line> wordLines(qsizetype offset, const Block &block, const QQuickItem *view) {
    const InlineLayout *label = nullptr;
    SourceSpan word{};
    for (const InlineLayout *each : block.labels)
        for (const SourceSpan &span : wordsIn(*each))
            if (!label || span.start < offset) {
                label = each;
                word = span;
            }
    return label ? textLines(label, word, view) : QList<Line>{whole(block, view)};
}

// Every line span covers; one that shows no text is on the word beside it.
QList<Line> linesOf(SourceSpan span, const QList<Block> &blocks, const QList<int> &starts, const QQuickItem *view) {
    QList<Line> lines;
    for (const Block &block : blocks) {
        if (block.span.start >= span.end || span.start >= block.span.end) continue;
        if (block.labels.isEmpty() && !block.nests) lines << whole(block, view);
        for (const InlineLayout *label : block.labels)
            lines << textLines(label, span, view);
    }
    if (!lines.isEmpty()) return lines;
    const Block *host = hostOf(span, blocks, starts);
    return host ? wordLines(span.start, *host, view) : lines;
}
} // namespace

RangeMarks::RangeMarks(QQuickItem *parent) : QQuickPaintedItem(parent) {
    connect(this, &RangeMarks::changed, this, &QQuickItem::polish);
    connect(this, &RangeMarks::styleChanged, this, &QQuickItem::update);
    connect(this, &QQuickItem::parentChanged, this, &QQuickItem::polish);
    connect(this, &QQuickItem::visibleChanged, this, &QQuickItem::polish);
    connect(this, &QQuickItem::widthChanged, this, &QQuickItem::polish);
    connect(this, &QQuickItem::heightChanged, this, &QQuickItem::polish);
}

void RangeMarks::updatePolish() {
    if (!m_page) return;
    // Under whatever the host lays over the view.
    if (parentItem() && parentItem() == m_page->parentItem()->parentItem()) stackAfter(m_page->parentItem());
    QList<Block> blocks;
    if (!m_marks.isEmpty()) addBlocks(m_page, -1, blocks);
    QSet<const QQuickItem *> movers{m_page};
    for (const Block &block : std::as_const(blocks))
        movers << block.item->parentItem();
    for (const QQuickItem *item : std::as_const(movers))
        for (const auto signal : {&QQuickItem::childrenChanged, &QQuickItem::visibleChanged, &QQuickItem::xChanged,
                                  &QQuickItem::yChanged, &QQuickItem::widthChanged, &QQuickItem::heightChanged})
            connect(item, signal, this, &QQuickItem::polish, Qt::UniqueConnection);
    blocks.removeIf([](const Block &block) { return !block.item->isVisible(); });
    std::stable_sort(blocks.begin(), blocks.end(),
                     [](const Block &a, const Block &b) { return a.span.start < b.span.start; });
    QList<int> starts = m_starts;
    std::sort(starts.begin(), starts.end());
    QVariantMap places;
    QList<Underline> underlines;
    const Line firstLine{m_page->mapRectToItem(this, m_firstLine), false};
    for (const QVariant &value : std::as_const(m_marks)) {
        const QVariantMap mark = value.toMap();
        const QString id = mark.value(u"id"_s).toString();
        const SourceSpan span = spanOf(mark);
        const QList<Line> lines = isAbove(span, starts) ? QList<Line>{firstLine} : linesOf(span, blocks, starts, this);
        if (lines.isEmpty()) continue;
        QRectF extent;
        for (const Line &line : lines) {
            extent |= line.rect;
            if (line.text && line.rect.intersects(boundingRect())) underlines << Underline{id, line.rect};
        }
        places[id] =
            QVariantMap{{u"first"_s, lines.first().rect}, {u"top"_s, extent.top()}, {u"bottom"_s, extent.bottom()}};
    }
    if (std::exchange(m_underlines, underlines) != underlines) update();
    if (places == m_places) return;
    m_places = places;
    emit placesChanged();
}

QString RangeMarks::markAt(QPointF point) const {
    QString mark;
    qreal nearest = std::numeric_limits<qreal>::infinity();
    for (const Underline &line : m_underlines) {
        const QRectF &text = line.text;
        const qreal dx = std::max({text.left() - point.x(), point.x() - text.right(), 0.0});
        const qreal dy = std::max({text.top() - point.y(), point.y() - text.bottom(), 0.0});
        const bool reached =
            2 * dx <= std::max(0.0, m_target - text.width()) && 2 * dy <= std::max(0.0, m_target - text.height());
        if (!reached || std::hypot(dx, dy) >= nearest) continue;
        nearest = std::hypot(dx, dy);
        mark = line.mark;
    }
    return mark;
}

void RangeMarks::paint(QPainter *painter) {
    for (const Underline &line : std::as_const(m_underlines)) {
        const bool focused = line.mark == m_focused;
        QPen pen(m_color, focused ? 2 * m_thickness : m_thickness, Qt::SolidLine, Qt::FlatCap);
        if (!focused) pen.setDashPattern({1, 2});
        painter->setPen(pen);
        const qreal y = line.text.bottom() - pen.widthF() / 2;
        painter->drawLine(QPointF(line.text.left(), y), QPointF(line.text.right(), y));
    }
}

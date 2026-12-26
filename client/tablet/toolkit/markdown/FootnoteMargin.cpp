#include "FootnoteMargin.h"
#include "InlineLayout.h"
#include <algorithm>

namespace {
// A laid-out block and the source it spans.
struct Block {
    const QQuickItem *item;
    SourceSpan span;
};

bool isBlock(const QQuickItem *item) { return item->metaObject()->indexOfProperty("block") >= 0; }

bool holds(SourceSpan span, qsizetype offset) { return span.start <= offset && offset < span.end; }

// Baseline on page of the line in item that shows offset.
std::optional<qreal> baselineAt(qsizetype offset, const QQuickItem *item, const QQuickItem *page) {
    for (const QQuickItem *child : item->childItems()) {
        const auto *label = qobject_cast<const InlineLayout *>(child);
        if (label && label->span() && holds(*label->span(), offset)) {
            const qreal line = label->lineContaining(offset)->rect.top() - label->topPadding();
            return label->mapToItem(page, {0, line + label->baselineOffset()}).y();
        }
        if (const auto found = baselineAt(offset, child, page)) return found;
    }
    return std::nullopt;
}
} // namespace

void FootnoteMargin::setPage(QQuickItem *page) {
    if (m_page == page) return;
    if (m_page) m_page->disconnect(this);
    m_page = page;
    if (page) connect(page, &QQuickItem::childrenChanged, this, &FootnoteMargin::watchBlocks);
    watchBlocks();
    emit pageChanged();
}

void FootnoteMargin::watchBlocks() {
    for (const QQuickItem *child : m_page ? m_page->childItems() : QList<QQuickItem *>()) {
        if (!isBlock(child)) continue;
        connect(child, &QQuickItem::yChanged, this, &QQuickItem::polish, Qt::UniqueConnection);
        connect(child, &QQuickItem::heightChanged, this, &QQuickItem::polish, Qt::UniqueConnection);
    }
    polish();
}

void FootnoteMargin::itemChange(ItemChange change, const ItemChangeData &data) {
    if (change == ItemChildAddedChange) {
        connect(data.item, &QQuickItem::heightChanged, this, &QQuickItem::polish);
        connect(data.item, &QQuickItem::baselineOffsetChanged, this, &QQuickItem::polish);
        polish();
    } else if (change == ItemChildRemovedChange) {
        data.item->disconnect(this);
        m_drops.remove(data.item);
        polish();
    }
    QQuickItem::itemChange(change, data);
}

void FootnoteMargin::geometryChange(const QRectF &next, const QRectF &old) {
    QQuickItem::geometryChange(next, old);
    m_drops.clear();
    polish();
}

void FootnoteMargin::updatePolish() {
    QList<Block> blocks;
    qreal end = 0;
    for (const QQuickItem *child : m_page ? m_page->childItems() : QList<QQuickItem *>()) {
        if (!isBlock(child)) continue;
        const QVariantMap block = child->property("block").toMap();
        blocks << Block{child, {block.value("start").toLongLong(), block.value("end").toLongLong()}};
        end = std::max(end, child->y() + child->height());
    }
    std::optional<qreal> above; // The bottom of the note above.
    bool unknown = false;       // Whether the note above lost its block to scrolling.
    for (QQuickItem *note : childItems()) {
        const QVariant reference = note->property("reference");
        if (!reference.isValid()) continue;
        const qsizetype offset = reference.toLongLong();
        const auto block = std::find_if(blocks.begin(), blocks.end(),
                                        [offset](const Block &each) { return holds(each.span, offset); });
        const auto baseline = block == blocks.end() ? std::nullopt : baselineAt(offset, block->item, m_page);
        note->setVisible(baseline.has_value());
        if (block == blocks.end()) {
            above.reset();
            unknown = true;
        }
        if (!baseline) continue;
        const qreal beside = *baseline - note->baselineOffset();
        if (above || !unknown) m_drops[note] = std::max(0.0, above.value_or(beside) - beside);
        note->setY(beside + m_drops.value(note));
        above = note->y() + note->height() + m_spacing;
    }
    const qreal overhang = std::max(0.0, above.value_or(end) - end);
    if (overhang == m_overhang) return;
    m_overhang = overhang;
    emit overhangChanged();
}

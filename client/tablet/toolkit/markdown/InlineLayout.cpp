#include "InlineLayout.h"
#include <QtGui/QMouseEvent>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGTextNode>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

InlineLayout::InlineLayout(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton);
    connect(this, &InlineLayout::inlinesChanged, this, &InlineLayout::rebuild);
    connect(this, &InlineLayout::styleChanged, this, &InlineLayout::rebuild);
    connect(this, &InlineLayout::fontChanged, this, &InlineLayout::relayout);
    connect(this, &InlineLayout::layoutChanged, this, &InlineLayout::relayout);
    connect(this, &InlineLayout::colorChanged, this, &QQuickItem::update);
}

void InlineLayout::setTopPadding(qreal value) {
    m_topPadding = value;
    emit layoutChanged();
}

void InlineLayout::setBottomPadding(qreal value) {
    m_bottomPadding = value;
    emit layoutChanged();
}

void InlineLayout::componentComplete() {
    QQuickItem::componentComplete();
    rebuild();
}

void InlineLayout::geometryChange(const QRectF &next, const QRectF &old) {
    QQuickItem::geometryChange(next, old);
    if (next.width() != old.width()) relayout();
}

void InlineLayout::rebuild() {
    if (!isComponentComplete()) return;
    m_document = InlineDocument::build(m_inlines, {m_codeFamily, m_highlightColor, m_linkColor});
    m_layout.setText(m_document.text);
    m_layout.setFormats(m_document.formats);
    relayout();
}

void InlineLayout::relayout() {
    if (!isComponentComplete()) return;
    QTextOption option{Qt::Alignment(m_alignment)};
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_layout.setTextOption(option);
    m_layout.setFont(m_font);
    m_layout.beginLayout();
    for (QTextLine line = m_layout.createLine(); line.isValid(); line = m_layout.createLine()) {
        line.setLineWidth(std::max(0.0, width() - 2 * m_padding));
        line.setPosition({0, line.lineNumber() * m_lineHeight});
    }
    m_layout.endLayout();
    setImplicitHeight(m_layout.lineCount() * m_lineHeight + topPadding() + bottomPadding());
    update();
}

QSGNode *InlineLayout::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = old ? static_cast<QSGTextNode *>(old) : window()->createTextNode();
    node->clear();
    node->setColor(m_color);
    node->addTextLayout({m_padding, topPadding()}, &m_layout);
    return node;
}

std::pair<int, Affinity> InlineLayout::caretAt(const QTextLine &line, qreal x) const {
    const int start = line.textStart(), length = line.textLength();
    // The caret after a forced break is the next line's.
    const int end = start + length - (length > 0 && m_document.text[start + length - 1] == QChar::LineSeparator);
    // Ties go to the caret facing x.
    const auto distance = [&line, x](int position) { return std::abs(x - line.cursorToX(position)); };
    int position = start;
    for (int next = start + 1; next <= end; ++next)
        if (m_layout.isValidCursorPosition(next)
            && (distance(next) < distance(position)
                || (distance(next) == distance(position) && x >= line.cursorToX(next))))
            position = next;
    const bool before = position == end || (position != start && x < line.cursorToX(position));
    return {position, before ? Affinity::Before : Affinity::After};
}

QVariantMap InlineLayout::sourceAt(QPointF point) const {
    const int line =
        std::clamp(int(std::floor((point.y() - topPadding()) / m_lineHeight)), 0, m_layout.lineCount() - 1);
    const auto [position, affinity] = caretAt(m_layout.lineAt(line), point.x() - m_padding);
    return {{u"offset"_s, m_document.map.source(position, affinity)},
            {u"affinity"_s, affinity == Affinity::Before ? u"before"_s : u"after"_s}};
}

QVariantList InlineLayout::fragments(qsizetype start, qsizetype end) const {
    const int from = m_document.map.render(start, Affinity::After), to = m_document.map.render(end, Affinity::Before);
    QVariantList rects;
    for (int index = 0; index < m_layout.lineCount(); ++index) {
        const QTextLine line = m_layout.lineAt(index);
        const int left = std::max(from, line.textStart()), right = std::min(to, line.textStart() + line.textLength());
        if (left > right || (left == right && from < to)) continue;
        const qreal x1 = line.cursorToX(left), x2 = line.cursorToX(right);
        rects << QRectF(m_padding + std::min(x1, x2), topPadding() + line.y(), std::abs(x2 - x1), m_lineHeight);
    }
    return rects;
}

QString InlineLayout::hrefAt(QPointF point) const {
    const int index = int(std::floor((point.y() - topPadding()) / m_lineHeight));
    if (index < 0 || index >= m_layout.lineCount()) return {};
    const QTextLine line = m_layout.lineAt(index);
    const qreal x = point.x() - m_padding;
    if (x < line.naturalTextRect().left() || x >= line.naturalTextRect().right()) return {};
    const auto [position, affinity] = caretAt(line, x);
    const int unit = affinity == Affinity::After ? position : position - 1;
    for (const InlineLink &link : m_document.links)
        if (link.start <= unit && unit < link.end) return link.href;
    return {};
}

void InlineLayout::mousePressEvent(QMouseEvent *event) {
    m_pressed = hrefAt(event->position());
    event->setAccepted(!m_pressed.isEmpty());
}

void InlineLayout::mouseReleaseEvent(QMouseEvent *event) {
    if (!m_pressed.isEmpty() && hrefAt(event->position()) == m_pressed) emit linkActivated(m_pressed);
    m_pressed.clear();
}

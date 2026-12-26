#include "InlineLayout.h"
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGTextNode>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {
// Half-open, so neighbouring rects share no point.
bool inside(const QRectF &rect, QPointF point) {
    return rect.left() <= point.x() && point.x() < rect.right() && rect.top() <= point.y() && point.y() < rect.bottom();
}
} // namespace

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
    setBaselineOffset(topPadding() + (m_layout.lineCount() ? m_layout.lineAt(0).ascent() : 0));
    update();
}

QSGNode *InlineLayout::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = old ? static_cast<QSGTextNode *>(old) : window()->createTextNode();
    node->clear();
    node->setColor(m_color);
    node->addTextLayout({m_padding, topPadding()}, &m_layout);
    return node;
}

int InlineLayout::caretEnd(const QTextLine &line) const {
    const int start = line.textStart(), length = line.textLength();
    // The caret after a forced break is the next line's.
    return start + length - (length > 0 && m_document.text[start + length - 1] == QChar::LineSeparator);
}

std::pair<int, Affinity> InlineLayout::caretAt(const QTextLine &line, qreal x) const {
    const int start = line.textStart(), end = caretEnd(line);
    // Ties go to the caret facing x.
    const auto distance = [&line, x](int position) { return std::abs(x - line.cursorToX(position)); };
    int position = start;
    for (int next = start + 1; next <= end; ++next)
        if (m_layout.isValidCursorPosition(next)
            && (distance(next) < distance(position)
                || (distance(next) == distance(position) && x >= line.cursorToX(next))))
            position = next;
    const bool before = (position == end && position > 0) || (position != start && x < line.cursorToX(position));
    return {position, before ? Affinity::Before : Affinity::After};
}

QTextLine InlineLayout::lineNear(qreal y) const {
    int index = 0;
    while (index + 1 < m_layout.lineCount() && topPadding() + m_layout.lineAt(index + 1).y() <= y)
        ++index;
    return m_layout.lineAt(index);
}

QTextLine InlineLayout::lineShowing(int render, Affinity affinity) const {
    const int count = m_layout.lineCount();
    for (int step = 0; step < count; ++step) {
        const QTextLine line = m_layout.lineAt(affinity == Affinity::Before ? step : count - 1 - step);
        if (line.textStart() <= render && render <= caretEnd(line)) return line;
    }
    return {};
}

void InlineLayout::draw(QPainter *painter) const {
    painter->setPen(m_color);
    m_layout.draw(painter, {m_padding, topPadding()});
}
PaintedLine InlineLayout::painted(const QTextLine &line) const {
    const qsizetype first = m_document.map.source(line.textStart(), Affinity::After);
    const QRectF text = line.naturalTextRect();
    return {first >= 0 ? first : m_document.map.source(line.textStart(), Affinity::Before),
            QRectF(m_padding + text.left(), topPadding() + line.y(), text.width(), m_lineHeight)};
}

std::optional<SourceSpan> InlineLayout::span() const {
    const QList<SourceRun> &runs = m_document.map.runs;
    if (runs.isEmpty()) return std::nullopt;
    return SourceSpan{runs.first().sourceStart, runs.last().sourceEnd};
}

std::optional<LineHit> InlineLayout::lineAt(QPointF point) const {
    if (!span()) return std::nullopt;
    const PaintedLine line = painted(lineNear(point.y()));
    return LineHit{line, inside(line.rect, point)};
}

std::optional<SourcePosition> InlineLayout::positionAt(QPointF point) const {
    if (!span()) return std::nullopt;
    const auto [position, affinity] = caretAt(lineNear(point.y()), point.x() - m_padding);
    return SourcePosition{m_document.map.source(position, affinity), affinity};
}

QList<Caret> InlineLayout::caretsNear(QPointF point) const {
    const QTextLine line = lineNear(point.y());
    QList<Caret> carets;
    for (int position = line.textStart(); position <= caretEnd(line); ++position)
        if (m_layout.isValidCursorPosition(position))
            carets << Caret{m_document.map.source(position, Affinity::Before),
                            m_document.map.source(position, Affinity::After),
                            QRectF(m_padding + line.cursorToX(position), topPadding() + line.y(), 0, m_lineHeight)};
    std::stable_sort(carets.begin(), carets.end(), [point](const Caret &a, const Caret &b) {
        return std::abs(a.edge.x() - point.x()) < std::abs(b.edge.x() - point.x());
    });
    return carets;
}

std::optional<QPointF> InlineLayout::caretPoint(SourcePosition position) const {
    const std::optional<SourceSpan> bounds = span();
    if (!bounds || position.offset < bounds->start || position.offset > bounds->end) return std::nullopt;
    const int render = m_document.map.render(position.offset, position.affinity);
    const QTextLine line = lineShowing(render, position.affinity);
    return QPointF(m_padding + line.cursorToX(render), topPadding() + line.y());
}

std::optional<PaintedLine> InlineLayout::lineContaining(qsizetype offset) const {
    const std::optional<QPointF> caret = caretPoint({offset, Affinity::After});
    if (!caret) return std::nullopt;
    return painted(lineNear(caret->y()));
}

QVariantMap InlineLayout::sourceAt(QPointF point) const {
    const SourcePosition hit = positionAt(point).value_or(SourcePosition{-1, Affinity::Before});
    return {{u"offset"_s, hit.offset}, {u"affinity"_s, hit.affinity == Affinity::Before ? u"before"_s : u"after"_s}};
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
    const QTextLine line = lineNear(point.y());
    if (!inside(painted(line).rect, point)) return {};
    const auto [position, affinity] = caretAt(line, point.x() - m_padding);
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

#pragma once
#include "InlineDocument.h"
#include <QtGui/QFont>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickItem>
#include <optional>

// A UTF-16 source offset and the unit it belongs to.
struct SourcePosition {
    qsizetype offset;
    Affinity affinity;
};

// UTF-16 source offsets [start, end).
struct SourceSpan {
    qsizetype start, end;
};

// One painted line, in label coordinates.
struct PaintedLine {
    qsizetype start; // Source offset where the line starts.
    QRectF rect;     // Natural text extent over the line's height.
};

// A point's nearest line, and whether it is on text.
struct LineHit {
    PaintedLine line;
    bool onText;
};

// A legal caret; a side past the text is -1.
struct Caret {
    qsizetype before, after; // Source offsets, equal unless markup lies between.
    QRectF edge;             // No width, as high as its line.
};

// Inlines in one QTextLayout that paints and hit-tests.
class InlineLayout : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList inlines MEMBER m_inlines NOTIFY inlinesChanged REQUIRED)
    // The parser's markup spans in the inlines' source.
    Q_PROPERTY(QVariantList frames MEMBER m_frames NOTIFY framesChanged)
    Q_PROPERTY(QFont font MEMBER m_font NOTIFY fontChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY colorChanged)
    Q_PROPERTY(QColor linkColor MEMBER m_linkColor NOTIFY styleChanged)
    Q_PROPERTY(QColor highlightColor MEMBER m_highlightColor NOTIFY styleChanged)
    Q_PROPERTY(QString codeFamily MEMBER m_codeFamily NOTIFY styleChanged)
    Q_PROPERTY(qreal lineHeight MEMBER m_lineHeight NOTIFY layoutChanged REQUIRED)
    Q_PROPERTY(int horizontalAlignment MEMBER m_alignment NOTIFY layoutChanged)
    Q_PROPERTY(qreal padding MEMBER m_padding NOTIFY layoutChanged)
    Q_PROPERTY(qreal topPadding READ topPadding WRITE setTopPadding NOTIFY layoutChanged)
    Q_PROPERTY(qreal bottomPadding READ bottomPadding WRITE setBottomPadding NOTIFY layoutChanged)
public:
    explicit InlineLayout(QQuickItem *parent = nullptr);
    qreal topPadding() const { return m_topPadding.value_or(m_padding); }
    void setTopPadding(qreal value);
    qreal bottomPadding() const { return m_bottomPadding.value_or(m_padding); }
    void setBottomPadding(qreal value);
    const QTextLayout &layout() const { return m_layout; }
    const SourceMap &sourceMap() const { return m_document.map; }
    const QList<InlineLink> &links() const { return m_document.links; }
    const QVariantList &frames() const { return m_frames; }
    // Source the label shows; none when it shows nothing.
    std::optional<SourceSpan> span() const;
    // Paints the text as the item shows it.
    void draw(QPainter *painter) const;
    // Nearest line to point; none without span().
    std::optional<LineHit> lineAt(QPointF point) const;
    // Source position of the caret nearest point; none without span().
    std::optional<SourcePosition> positionAt(QPointF point) const;
    // Carets on the line nearest point, nearest first.
    QList<Caret> caretsNear(QPointF point) const;
    // Caret x and its line's top; none outside span().
    std::optional<QPointF> caretPoint(SourcePosition position) const;
    // Line showing the unit at offset; none outside span().
    std::optional<PaintedLine> lineContaining(qsizetype offset) const;
    // Source offset nearest point, with the side of its glyph.
    Q_INVOKABLE QVariantMap sourceAt(QPointF point) const;
    // One rect per line of the source range [start, end).
    Q_INVOKABLE QVariantList fragments(qsizetype start, qsizetype end) const;
signals:
    void inlinesChanged();
    void framesChanged();
    void fontChanged();
    void colorChanged();
    void styleChanged();
    void layoutChanged();
    void linkActivated(const QString &href);

protected:
    void componentComplete() override;
    void geometryChange(const QRectF &next, const QRectF &old) override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void rebuild();
    void relayout();
    // Last legal caret position on line.
    int caretEnd(const QTextLine &line) const;
    // Nearest legal caret to x, and x's side of it.
    std::pair<int, Affinity> caretAt(const QTextLine &line, qreal x) const;
    // Line whose band holds y, else the nearest.
    QTextLine lineNear(qreal y) const;
    // Line with a caret at render; Before takes the earlier.
    QTextLine lineShowing(int render, Affinity affinity) const;
    PaintedLine painted(const QTextLine &line) const;
    QString hrefAt(QPointF point) const;
    QVariantList m_inlines, m_frames;
    QFont m_font;
    QColor m_color, m_linkColor, m_highlightColor;
    QString m_codeFamily;
    qreal m_lineHeight = 0, m_padding = 0;
    std::optional<qreal> m_topPadding, m_bottomPadding;
    int m_alignment = Qt::AlignLeft;
    InlineDocument m_document;
    QTextLayout m_layout;
    QString m_pressed;
};

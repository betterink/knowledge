#pragma once
#include "InlineDocument.h"
#include <QtGui/QFont>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickItem>
#include <optional>

// Inlines in one QTextLayout that paints and hit-tests.
class InlineLayout : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList inlines MEMBER m_inlines NOTIFY inlinesChanged REQUIRED)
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
    // Source offset nearest point, with the side of its glyph.
    Q_INVOKABLE QVariantMap sourceAt(QPointF point) const;
    // One rect per line of the source range [start, end).
    Q_INVOKABLE QVariantList fragments(qsizetype start, qsizetype end) const;
signals:
    void inlinesChanged();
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
    // Nearest legal caret to x, and x's side of it.
    std::pair<int, Affinity> caretAt(const QTextLine &line, qreal x) const;
    QString hrefAt(QPointF point) const;
    QVariantList m_inlines;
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

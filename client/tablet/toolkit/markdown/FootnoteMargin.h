#pragma once
#include <QtCore/QHash>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickItem>

// Stacks its notes in a page's margin, each beside the line that its reference offset is on.
class FootnoteMargin : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    // Holds the page's blocks; only those near the viewport exist.
    Q_PROPERTY(QQuickItem *page READ page WRITE setPage NOTIFY pageChanged REQUIRED)
    Q_PROPERTY(qreal spacing MEMBER m_spacing NOTIFY spacingChanged)
    // How far the last note reaches below the last block.
    Q_PROPERTY(qreal overhang READ overhang NOTIFY overhangChanged)
public:
    using QQuickItem::QQuickItem;
    QQuickItem *page() const { return m_page; }
    void setPage(QQuickItem *page);
    qreal overhang() const { return m_overhang; }
signals:
    void pageChanged();
    void spacingChanged();
    void overhangChanged();

protected:
    void updatePolish() override;
    void geometryChange(const QRectF &next, const QRectF &old) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    void watchBlocks();
    QQuickItem *m_page = nullptr;
    qreal m_spacing = 0, m_overhang = 0;
    // How far notes above pushed each note down.
    QHash<const QQuickItem *, qreal> m_drops;
};

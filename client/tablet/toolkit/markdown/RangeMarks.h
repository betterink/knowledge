#pragma once
#include "InlineLayout.h"
#include <QtQuick/QQuickPaintedItem>

// Underlines source ranges; beside the view, so its pictures lack them.
class RangeMarks : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    // Holds the view's blocks; only those near the viewport exist.
    Q_PROPERTY(QQuickItem *page MEMBER m_page NOTIFY changed REQUIRED)
    // Where each block of the source starts, loaded or not.
    Q_PROPERTY(QList<int> starts MEMBER m_starts NOTIFY changed REQUIRED)
    // Maps with id, start and end.
    Q_PROPERTY(QVariantList marks MEMBER m_marks NOTIFY changed REQUIRED)
    Q_PROPERTY(QString focused MEMBER m_focused NOTIFY changed)
    // By ID: the first line's rect, and the top and bottom of all lines.
    Q_PROPERTY(QVariantMap places READ places NOTIFY placesChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed)
    Q_PROPERTY(qreal thickness MEMBER m_thickness NOTIFY changed)
    // The least width and height a line has for a tap.
    Q_PROPERTY(qreal target MEMBER m_target NOTIFY changed)
public:
    explicit RangeMarks(QQuickItem *parent = nullptr);
    QVariantMap places() const { return m_places; }
    // The underlined mark that a tap at point means, or empty.
    Q_INVOKABLE QString markAt(QPointF point) const;
    void paint(QPainter *painter) override;
signals:
    void changed();
    void placesChanged();

protected:
    void updatePolish() override;

private:
    // One line of a mark's text.
    struct Underline {
        QString mark;
        QRectF text;
    };
    QQuickItem *m_page = nullptr;
    QList<int> m_starts;
    QVariantList m_marks;
    QString m_focused;
    QColor m_color;
    qreal m_thickness = 1, m_target = 0;
    QVariantMap m_places;
    QList<Underline> m_underlines;
};

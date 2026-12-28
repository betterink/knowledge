#pragma once
#include <QtCore/QLineF>
#include <QtQuick/QQuickItem>
#include <optional>

// Takes two moving fingers from the items beneath; leaves one alone.
// The pen cancels a pinch, and none starts while it is down.
class PinchGesture : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)
public:
    explicit PinchGesture(QQuickItem *parent = nullptr);
    bool isActive() const { return m_pair && m_pair->hasMoved; }
signals:
    void activeChanged();
    void started(QPointF centre);
    // Since the start, in this item's coordinates.
    void updated(qreal scale, QPointF centre, QPointF translation);
    void finished();
    // Not meant as a pinch, so put everything back.
    void canceled();
protected:
    bool eventFilter(QObject *, QEvent *) override;
    void itemChange(ItemChange, const ItemChangeData &) override;
    void geometryChange(const QRectF &, const QRectF &) override;
private:
    // Touch ids, and where both were when the second came down.
    struct Pair {
        int first, second;
        QLineF from;
        bool hasMoved = false;
    };
    std::optional<Pair> m_pair;
    // Kept from the items beneath until the last finger lifts.
    bool m_isTaken = false;
    bool m_isPenDown = false;
    // Whether the touch is taken.
    bool follow(QTouchEvent *);
    void pairUp(const QTouchEvent *);
    void move(const QTouchEvent *, const QLineF &fingers);
    void end(void (PinchGesture::*how)());
};

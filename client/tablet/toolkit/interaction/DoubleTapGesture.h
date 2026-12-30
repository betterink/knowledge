#pragma once
#include <QtCore/QMap>
#include <QtQuick/QQuickItem>
#include <optional>

// Two fingers tapping twice; the items beneath get neither tap.
class DoubleTapGesture : public QQuickItem {
    Q_OBJECT
public:
    explicit DoubleTapGesture(QQuickItem *parent = nullptr);
signals:
    void doubleTapped();
protected:
    bool eventFilter(QObject *, QEvent *) override;
private:
    // The fingers since the screen was last free.
    struct Touch {
        quint64 since;
        // Where each finger came down.
        QMap<int, QPointF> presses;
        bool isTap;
    };
    std::optional<Touch> m_touch;
    // When the first tap of two ended.
    std::optional<quint64> m_first;
    // Kept from the items beneath until the last finger lifts.
    bool m_isTaken = false;
    bool m_isPenDown = false;
    // Whether the touch is taken.
    bool follow(QTouchEvent *);
    void forget();
};

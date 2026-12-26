#include "PinchGesture.h"
#include "Popups.h"
#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtGui/QStyleHints>
#include <QtGui/QTabletEvent>
#include <QtGui/QTouchEvent>
#include <utility>

PinchGesture::PinchGesture(QQuickItem *parent) : QQuickItem(parent) {
    // Sees the pen before a stroke surface takes it.
    QCoreApplication::instance()->installEventFilter(this);
}
bool PinchGesture::eventFilter(QObject *watched, QEvent *event) {
    switch (event->type()) {
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease:
        m_isPenDown = static_cast<QTabletEvent *>(event)->buttons() != Qt::NoButton;
        if (m_isPenDown) end(&PinchGesture::canceled);
        return false;
    case QEvent::TouchCancel:
        if (watched != window()) return false;
        end(&PinchGesture::canceled);
        m_isTaken = false;
        return false;
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
        if (watched != window() || !follow(static_cast<QTouchEvent *>(event))) return false;
        event->accept();
        return true;
    default: return false;
    }
}
bool PinchGesture::follow(QTouchEvent *touch) {
    const auto finger = [&](int id) -> std::optional<QPointF> {
        const QEventPoint *point = touch->pointById(id);
        if (!point || point->state() == QEventPoint::Released) return std::nullopt;
        return mapFromScene(point->position());
    };
    if (m_pair) {
        const auto first = finger(m_pair->first), second = finger(m_pair->second);
        if (first && second) move(touch, {*first, *second});
        else end(&PinchGesture::finished);
    } else if (touch->touchPointStates().testFlag(QEventPoint::Pressed)) pairUp(touch);
    return touch->type() == QEvent::TouchEnd ? std::exchange(m_isTaken, false) : m_isTaken;
}
void PinchGesture::pairUp(const QTouchEvent *touch) {
    if (m_isPenDown || !isVisible() || !isEnabled()) return;
    QList<QEventPoint> fingers = touch->points();
    fingers.removeIf([this](const QEventPoint &finger) {
        return finger.state() == QEventPoint::Released || !contains(mapFromScene(finger.position()))
               || underPopup(window(), finger.position());
    });
    if (fingers.size() != 2) return;
    const QLineF from(mapFromScene(fingers[0].position()), mapFromScene(fingers[1].position()));
    m_pair = {fingers[0].id(), fingers[1].id(), from};
}
void PinchGesture::move(const QTouchEvent *touch, const QLineF &fingers) {
    const QLineF from = m_pair->from;
    if (!m_pair->hasMoved) {
        const int slip = QGuiApplication::styleHints()->startDragDistance();
        if (QLineF(from.p1(), fingers.p1()).length() < slip && QLineF(from.p2(), fingers.p2()).length() < slip) return;
        // Items beneath let go; sent past this filter.
        QTouchEvent cancel(QEvent::TouchCancel, touch->pointingDevice(), touch->modifiers());
        static_cast<QObject *>(window())->event(&cancel);
        m_isTaken = true;
        m_pair->hasMoved = true;
        emit activeChanged();
        emit started(from.center());
    }
    emit updated(fingers.length() / from.length(), fingers.center(), fingers.center() - from.center());
}
void PinchGesture::end(void (PinchGesture::*how)()) {
    const bool wasActive = isActive();
    m_pair.reset();
    if (!wasActive) return;
    emit activeChanged();
    emit(this->*how)();
}
void PinchGesture::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemVisibleHasChanged || change == ItemEnabledHasChanged) end(&PinchGesture::canceled);
}
void PinchGesture::geometryChange(const QRectF &next, const QRectF &old) {
    QQuickItem::geometryChange(next, old);
    // Its coordinates changed, as when the screen turns.
    if (next.size() != old.size()) end(&PinchGesture::canceled);
}

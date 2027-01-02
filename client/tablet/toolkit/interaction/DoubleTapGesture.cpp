#include "DoubleTapGesture.h"
#include "Popups.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QLineF>
#include <QtGui/QGuiApplication>
#include <QtGui/QStyleHints>
#include <QtGui/QTabletEvent>
#include <QtGui/QTouchEvent>
#include <utility>

DoubleTapGesture::DoubleTapGesture(QQuickItem *parent) : QQuickItem(parent) {
    // Sees the pen before a stroke surface takes it.
    QCoreApplication::instance()->installEventFilter(this);
}
bool DoubleTapGesture::eventFilter(QObject *watched, QEvent *event) {
    switch (event->type()) {
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease:
        m_isPenDown = static_cast<QTabletEvent *>(event)->buttons() != Qt::NoButton;
        if (m_isPenDown) forget();
        return false;
    case QEvent::TouchCancel:
        if (watched != window()) return false;
        forget();
        m_touch.reset();
        m_isTaken = false;
        return false;
    case QEvent::TouchBegin:
        // An end that another filter took never came.
        if (watched == window()) {
            m_touch.reset();
            m_isTaken = false;
        }
        [[fallthrough]];
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
        if (watched != window() || !follow(static_cast<QTouchEvent *>(event))) return false;
        event->accept();
        return true;
    default: return false;
    }
}
void DoubleTapGesture::forget() {
    m_first.reset();
    if (m_touch) m_touch->isTap = false;
}
bool DoubleTapGesture::follow(QTouchEvent *touch) {
    const bool isEnd = touch->type() == QEvent::TouchEnd;
    if (m_isTaken) return isEnd ? std::exchange(m_isTaken, false) : true;
    if (!m_touch) m_touch = Touch{touch->timestamp(), {}, !m_isPenDown};
    Touch now = *m_touch;
    const QStyleHints *hints = QGuiApplication::styleHints();
    const quint64 interval = quint64(hints->mouseDoubleClickInterval());
    const QEventPoint::States states = touch->touchPointStates();
    const bool hasLifted = states.testFlag(QEventPoint::Released);
    // A finger that replaces another was never beside it.
    const bool isRelay = hasLifted && states.testFlag(QEventPoint::Pressed);
    for (const QEventPoint &finger : touch->points()) {
        const QPointF at = mapFromScene(finger.position());
        if (finger.state() == QEventPoint::Pressed) {
            now.isTap = now.isTap && contains(at) && !underPopup(window(), finger.position());
            now.presses.insert(finger.id(), at);
        }
        const qreal slip = QLineF(now.presses.value(finger.id(), at), at).length();
        now.isTap = now.isTap && slip < hints->startDragDistance();
    }
    now.isTap = now.isTap && !isRelay && isVisible() && isEnabled() && touch->timestamp() - now.since <= interval;
    const bool isTapped = hasLifted && now.isTap && now.presses.size() == 2;
    m_touch = isEnd ? std::nullopt : std::optional(now);
    if (!isTapped) {
        if (hasLifted) m_first.reset();
        return false;
    }
    // Items beneath let go; sent past this filter.
    QTouchEvent cancel(QEvent::TouchCancel, touch->pointingDevice(), touch->modifiers());
    static_cast<QObject *>(window())->event(&cancel);
    m_isTaken = !isEnd;
    m_touch.reset();
    if (m_first && now.since - *m_first <= interval) {
        m_first.reset();
        emit doubleTapped();
    } else {
        m_first = touch->timestamp();
    }
    return true;
}

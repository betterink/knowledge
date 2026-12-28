#include "TabletNavigation.h"
#include "Popups.h"
#include <QtGui/QTabletEvent>
#include <QtGui/QMouseEvent>
#include <QtCore/QCoreApplication>

namespace {

bool isPen(QEvent::Type type) {
    return type == QEvent::TabletPress || type == QEvent::TabletMove || type == QEvent::TabletRelease;
}

void sendMouse(QQuickWindow *window, QTabletEvent *tablet) {
    const auto type = tablet->type();
    const auto mouseType = type == QEvent::TabletPress     ? QEvent::MouseButtonPress
                           : type == QEvent::TabletRelease ? QEvent::MouseButtonRelease
                                                           : QEvent::MouseMove;
    const auto button = type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent mouse(mouseType, tablet->position(), tablet->globalPosition(), button, buttons, tablet->modifiers());
    mouse.setTimestamp(tablet->timestamp());
    QCoreApplication::sendEvent(window, &mouse);
    tablet->accept();
}

// Qt's overlay filters the window and takes a pen beside a modal popup without closing it.
class PopupNavigation : public QObject {
public:
    explicit PopupNavigation(QQuickWindow *window) : m_window(window) {
        QCoreApplication::instance()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched != m_window || !isPen(event->type())) return false;
        auto *tablet = static_cast<QTabletEvent *>(event);
        if (event->type() == QEvent::TabletPress) m_navigating = underPopup(m_window, tablet->position());
        if (!m_navigating) return false;
        m_navigating = event->type() != QEvent::TabletRelease;
        sendMouse(m_window, tablet);
        return true;
    }

private:
    QPointer<QQuickWindow> m_window;
    bool m_navigating = false;
};

} // namespace

TabletNavigation::TabletNavigation(QQuickWindow *window, QQuickItem *canvas) : m_window(window), m_canvas(canvas) {
    if (!window) return;
    window->installEventFilter(this);
    (new PopupNavigation(window))->setParent(this);
}
bool TabletNavigation::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_window || !m_window) return false;
    const auto type = event->type();
    if (!isPen(type)) return false;
    auto *tablet = static_cast<QTabletEvent *>(event);
    if (type == QEvent::TabletPress) {
        // The native canvas already consumes its tablet events. Never duplicate them.
        if (m_canvas && m_canvas->isVisible() && m_canvas->isEnabled()
            && m_canvas->contains(m_canvas->mapFromScene(tablet->position()))) {
            m_navigating = false;
            return false;
        }
        m_navigating = true;
    }
    if (!m_navigating) return false;
    if (type == QEvent::TabletRelease) m_navigating = false;
    sendMouse(m_window, tablet);
    return true;
}

#include "TabletNavigation.h"
#include "StrokeSurface.h"
#include "TestApplication.h"
#include <QtGui/QPointingDevice>
#include <QtGui/QTabletEvent>
#include <QtGui/QMouseEvent>
#include <QtCore/QDebug>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <memory>

class TestWindow : public QQuickWindow {
public:
    int presses = 0, moves = 0, releases = 0;
    bool event(QEvent *event) override {
        if (event->type() == QEvent::MouseButtonPress) {
            ++presses;
            return true;
        }
        if (event->type() == QEvent::MouseMove) {
            ++moves;
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            ++releases;
            return true;
        }
        return QQuickWindow::event(event);
    }
};

namespace {

// Whether anything took it.
bool send(QQuickWindow &window, QEvent::Type type, QPointF position) {
    static const QPointingDevice pen("test pen", 123, QInputDevice::DeviceType::Stylus,
                                     QPointingDevice::PointerType::Pen,
                                     QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    const auto button = type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
    QTabletEvent event(type, &pen, position, position, 0.5, 0, 0, 0, 0, 0, Qt::NoModifier, button, buttons);
    event.ignore();
    QCoreApplication::sendEvent(&window, &event);
    return event.isAccepted();
}

// A window whose popup, and so Qt's overlay, comes after its navigation and its surface.
int popups() {
    QQuickWindow window;
    window.resize(200, 200);
    window.show();
    const TabletNavigation navigation(&window, nullptr);
    StrokeSurface surface(window.contentItem());
    surface.setSize({200, 200});
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Templates as T
        Item {
            property alias popup: popup
            T.Popup {
                id: popup
                x: 50; y: 50; width: 100; height: 100; modal: true
                contentItem: Item {}
            }
        }
    )",
                      {});
    const std::unique_ptr<QObject> page(component.create());
    auto *item = qobject_cast<QQuickItem *>(page.get());
    if (!item) return 1;
    item->setParentItem(window.contentItem());
    auto *popup = page->property("popup").value<QObject *>();
    const auto open = [&] {
        QMetaObject::invokeMethod(popup, "open");
        QCoreApplication::processEvents();
    };
    const auto tap = [&](QPointF at) {
        const bool isTaken = send(window, QEvent::TabletPress, at);
        return send(window, QEvent::TabletRelease, at) && isTaken;
    };
    open();
    if (!tap({100, 100}) || !popup->property("visible").toBool()) return 2;
    if (!tap({10, 10}) || popup->property("visible").toBool() || surface.strokeCount() != 0) return 3;
    // A pen that hovers after its lift presses nothing.
    if (send(window, QEvent::TabletMove, {20, 20})) return 4;
    if (!tap({10, 10}) || surface.strokeCount() != 1) return 5;
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    if (const int failure = popups()) {
        qWarning() << "Pen routing around a popup failed check" << failure;
        return 10 + failure;
    }
    TestWindow window;
    window.resize(200, 200);
    window.show();
    StrokeSurface canvas(window.contentItem());
    canvas.setX(50);
    canvas.setY(50);
    canvas.setWidth(100);
    canvas.setHeight(100);
    TabletNavigation navigation(&window, &canvas);
    send(window, QEvent::TabletPress, {10, 10});
    send(window, QEvent::TabletMove, {70, 70}); // Moving into the canvas must keep the pointer grab.
    send(window, QEvent::TabletRelease, {70, 70});
    if (window.presses != 1 || window.moves != 1 || window.releases != 1 || canvas.strokeCount() != 0) return 1;
    send(window, QEvent::TabletPress, {60, 60});
    send(window, QEvent::TabletMove, {90, 90});
    send(window, QEvent::TabletRelease, {10, 10}); // Leaving the canvas must finish the original stroke.
    if (window.presses != 1 || window.releases != 1 || canvas.strokeCount() != 1 || canvas.tabletEvents() != 3) {
        qWarning() << "Canvas isolation failed:" << window.presses << window.releases << canvas.strokeCount()
                   << canvas.tabletEvents() << canvas.window() << &window;
        return 2;
    }
    qInfo() << "PASS: pen navigation press/move/release and native-canvas isolation";
    return 0;
}

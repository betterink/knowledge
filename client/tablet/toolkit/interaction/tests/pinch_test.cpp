#include "PinchGesture.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "Toolkit.h"
#include "Viewport.h"
#include <QtCore/QMap>
#include <QtGui/QTabletEvent>
#include <QtGui/qtestsupport_gui.h>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickWindow>
#include <memory>

namespace {

using Fingers = QMap<int, QPointF>;

// A list to scroll and tap under a pinch, and a surface that takes the pen.
constexpr auto source = R"(
    import QtQuick
    import QtQuick.Templates as T
    import Ink.Toolkit
    import "qrc:/toolkit"
    Window {
        id: window
        width: 300; height: 400; visible: true
        property int taps: 0
        property alias surface: surface
        property alias list: list
        property alias pinch: pinch
        property alias popup: popup
        RotatedSurface {
            id: surface
            ListView {
                id: list
                anchors.fill: parent
                model: 100
                delegate: MouseArea { width: 300; height: 40; onClicked: ++window.taps }
            }
            PinchGesture { id: pinch; anchors { fill: parent; topMargin: 100 } }
            StrokeSurface { anchors.fill: parent; captureOnly: true }
        }
        T.Popup { id: popup; parent: T.Overlay.overlay; y: 200; width: 300; height: 100 }
    })";

struct Page {
    QPointingDevice pen{"pen",
                        1,
                        QInputDevice::DeviceType::Stylus,
                        QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position,
                        1,
                        1};
    Fingers down;
    QStringList log;
    qreal scale = 0;
    QPointF start, centre, translation;
    QQmlEngine engine;
    std::unique_ptr<QQuickWindow> window;
    PinchGesture *pinch;

    Page() {
        QQmlComponent component(&engine);
        component.setData(source, QUrl());
        window.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!window) qFatal("%s", qPrintable(component.errorString()));
        pinch = item<PinchGesture>("pinch");
        QObject::connect(pinch, &PinchGesture::started, [this](QPointF at) {
            log.append("started");
            start = at;
        });
        QObject::connect(pinch, &PinchGesture::updated, [this](qreal by, QPointF at, QPointF moved) {
            scale = by;
            centre = at;
            translation = moved;
        });
        QObject::connect(pinch, &PinchGesture::finished, [this] { log.append("finished"); });
        QObject::connect(pinch, &PinchGesture::canceled, [this] { log.append("canceled"); });
        check(waitUntil([this] { return pinch->height() == 300; }), "the window is laid out");
    }
    template <typename Item> Item *item(const char *name) const { return window->property(name).value<Item *>(); }
    qreal scrolled() const { return item<QQuickItem>("list")->property("contentY").toReal(); }
    // Brings every finger to where it is on the gesture's item, and lifts those left out.
    void touch(const Fingers &next) {
        static QPointingDevice *screen = QTest::createTouchDevice();
        QList<QEventPoint> points;
        const auto add = [&](int id, QEventPoint::State state, QPointF at) {
            const QPointF position = pinch->mapToScene(at);
            points.append(QEventPoint(id, state, position, window->mapToGlobal(position)));
        };
        for (auto [id, at] : next.asKeyValueRange())
            add(id, down.contains(id) ? QEventPoint::Updated : QEventPoint::Pressed, at);
        for (auto [id, at] : down.asKeyValueRange())
            if (!next.contains(id)) add(id, QEventPoint::Released, at);
        down = next;
        qt_handleTouchEventv2(window.get(), screen, points);
        // Qt holds a move back until the next frame.
        bool isShown = false;
        const auto shown = QObject::connect(window.get(), &QQuickWindow::frameSwapped, [&] { isShown = true; });
        window->update();
        check(waitUntil([&] { return isShown; }), "a frame follows the touch");
        QObject::disconnect(shown);
    }
    int taps() const { return window->property("taps").toInt(); }
    void tap(int id, Fingers others = {}) {
        const Fingers before = others;
        others.insert(id, {50, 50});
        touch(others);
        touch(before);
    }
    // Puts two fingers down and spreads them to twice as far.
    void spread() {
        touch({{0, {100, 100}}, {1, {200, 100}}});
        touch({{0, {50, 100}}, {1, {250, 100}}});
    }
    void sendPen(QEvent::Type type) {
        const Qt::MouseButtons held = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
        QTabletEvent event(type, &pen, {20, 300}, {20, 300}, 0.5, 0, 0, 0, 0, 0, Qt::NoModifier, Qt::LeftButton, held);
        QCoreApplication::sendEvent(window.get(), &event);
    }
};

void pinching() {
    Page page;
    page.touch({{0, {100, 100}}, {1, {200, 100}}});
    page.touch({{0, {97, 100}}, {1, {203, 100}}});
    check(page.log.isEmpty() && !page.pinch->isActive(), "two resting fingers do nothing");
    page.touch({{0, {50, 100}}, {1, {250, 100}}});
    check(page.log == QStringList{"started"} && page.start == QPointF(150, 100) && page.pinch->isActive(),
          "a pinch starts between the fingers");
    check(page.scale == 2 && page.centre == QPointF(150, 100) && page.translation == QPointF(), "spreading scales");
    page.touch({{0, {120, 130}}, {1, {220, 130}}});
    check(page.scale == 1 && page.centre == QPointF(170, 130) && page.translation == QPointF(20, 30),
          "fingers that move together translate");
    page.touch({{0, {120, 130}}, {1, {220, 130}}, {2, {150, 200}}});
    check(page.scale == 1 && page.translation == QPointF(20, 30), "a third finger changes nothing");
    page.touch({{0, {120, 130}}, {2, {150, 200}}});
    check(page.log == QStringList({"started", "finished"}) && !page.pinch->isActive(), "lifting a finger finishes");
    page.touch({{0, {120, 30}}});
    page.touch({{0, {120, 60}}, {1, {220, 60}}});
    page.touch({{0, {120, 60}}, {1, {270, 60}}});
    check(page.log.size() == 3 && page.scale == 1.5, "a finger put back starts another pinch");
    page.touch({});
    check(page.log.size() == 4 && page.scrolled() == 0, "none of it reaches the list");
}

void scrolling() {
    Page page;
    page.touch({{0, {150, 250}}});
    for (const qreal y : {230, 200, 170, 150})
        page.touch({{0, {150, y}}});
    const qreal scrolled = page.scrolled();
    check(scrolled > 0 && page.log.isEmpty(), "one finger scrolls the list");
    page.touch({{0, {150, 150}}, {1, {150, 50}}});
    page.touch({{0, {150, 200}}, {1, {150, 50}}});
    check(page.log == QStringList{"started"} && page.scale == 1.5, "a second finger turns a scroll into a pinch");
    page.touch({{0, {150, 250}}});
    page.touch({{0, {150, 50}}});
    page.tap(1, page.down);
    page.touch({});
    check(!waitUntil([&] { return page.scrolled() != scrolled; }, 100) && page.taps() == 0,
          "what the fingers do after a pinch stays from the list");
    page.tap(0);
    check(page.taps() == 1, "the next finger taps again");
    page.touch({{0, {150, 250}}});
    for (const qreal y : {230, 200, 170, 150})
        page.touch({{0, {150, y}}});
    check(page.scrolled() > scrolled, "and scrolls again");
}

void writing() {
    Page page;
    page.spread();
    page.sendPen(QEvent::TabletPress);
    check(page.log == QStringList({"started", "canceled"}), "the pen cancels a pinch");
    page.touch({{0, {20, 100}}, {1, {280, 100}}});
    page.touch({});
    page.spread();
    check(page.log.size() == 2, "none starts while the pen is down");
    page.sendPen(QEvent::TabletRelease);
    page.touch({{0, {20, 100}}, {1, {280, 100}}});
    check(page.log.size() == 2, "a resting hand starts none when the pen lifts");
    page.touch({});
    page.spread();
    check(page.log.size() == 3 && page.log.last() == "started", "new fingers do");
}

void turning() {
    for (int turns = 0; turns < 4; ++turns) {
        Page page;
        page.item<QQuickItem>("surface")->setProperty("quarterTurns", turns);
        page.spread();
        page.touch({{0, {60, 130}}, {1, {260, 130}}});
        check(page.start == QPointF(150, 100) && page.scale == 2 && page.centre == QPointF(160, 130)
                  && page.translation == QPointF(10, 30),
              QString("a pinch follows the page after %1 quarter turns").arg(turns));
        page.item<QQuickItem>("surface")->setProperty("quarterTurns", turns + 1);
        check(page.log == QStringList({"started", "canceled"}), "turning the page cancels it");
    }
}

void blocking() {
    Page page;
    page.touch({{0, {150, 100}}, {1, {150, -50}}});
    page.touch({{0, {150, 200}}, {1, {150, -50}}});
    check(page.log.isEmpty(), "a finger beside the item makes no pinch");
    page.touch({});
    QMetaObject::invokeMethod(page.item<QObject>("popup"), "open");
    page.spread();
    check(page.log.isEmpty(), "a popup keeps the fingers on it");
    page.touch({});
    QMetaObject::invokeMethod(page.item<QObject>("popup"), "close");
    page.spread();
    page.pinch->setVisible(false);
    check(page.log == QStringList({"started", "canceled"}), "hiding the item cancels the pinch");
    page.touch({});
    page.spread();
    check(page.log.size() == 2, "a hidden item starts none");
    page.touch({});
    page.pinch->setVisible(true);
    page.spread();
    QTouchEvent cancel(QEvent::TouchCancel, QPointingDevice::primaryPointingDevice());
    QCoreApplication::sendEvent(page.window.get(), &cancel);
    check(page.log.size() == 4 && page.log.last() == "canceled", "so does a palm that the driver reports");
}

void zooming() {
    // The content under the first centre, (100, 40), is (60, 40).
    const Viewport start{2, {10, 20}};
    const auto isHeld = [](const Viewport &view, QPointF centre) {
        return QLineF(view.offset + centre / view.zoom, {60, 40}).length() < 1e-9;
    };
    const Viewport larger = pinched(start, 1.5, {110, 60}, {10, 20}, 0.5, 10);
    check(larger.zoom == 3 && isHeld(larger, {110, 60}), "the content under the fingers follows them");
    const Viewport most = pinched(start, 9, {110, 60}, {10, 20}, 0.5, 10);
    check(most.zoom == 10 && isHeld(most, {110, 60}), "also at the largest zoom");
    const Viewport least = pinched(start, 0.1, {110, 60}, {10, 20}, 0.5, 10);
    check(least.zoom == 0.5 && isHeld(least, {110, 60}), "and at the smallest");
    check(pinched(start, 1, {110, 60}, {10, 20}, 4, 10).zoom == 2, "a move keeps a zoom outside the limits");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    Ink::registerTypes();
    pinching();
    scrolling();
    writing();
    turning();
    blocking();
    zooming();
    return failures ? 1 : 0;
}

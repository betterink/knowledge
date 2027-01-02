#include "DoubleTapGesture.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "Toolkit.h"
#include <QtCore/QMap>
#include <QtGui/QStyleHints>
#include <QtGui/QTabletEvent>
#include <QtGui/qtestsupport_gui.h>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>
#include <memory>

namespace {

using Fingers = QMap<int, QPointF>;

// A list under the gesture; a surface takes the pen.
constexpr auto source = R"(
    import QtQuick
    import QtQuick.Templates as T
    import Ink.Toolkit
    Window {
        id: window
        width: 300; height: 400; visible: true
        property int taps: 0
        property int doubles: 0
        property alias list: list
        property alias gesture: gesture
        property alias popup: popup
        property alias pinch: pinch
        ListView {
            id: list
            anchors.fill: parent
            model: 100
            delegate: MouseArea { width: 300; height: 40; onClicked: ++window.taps }
        }
        DoubleTapGesture {
            id: gesture
            anchors { fill: parent; topMargin: 100 }
            onDoubleTapped: ++window.doubles
        }
        PinchGesture { id: pinch; anchors.fill: parent; enabled: false }
        StrokeSurface { anchors.fill: parent; captureOnly: true }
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
    QQmlEngine engine;
    std::unique_ptr<QQuickWindow> window;
    DoubleTapGesture *gesture;
    const int interval = QGuiApplication::styleHints()->mouseDoubleClickInterval();

    Page() {
        QQmlComponent component(&engine);
        component.setData(source, QUrl());
        window.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!window) qFatal("%s", qPrintable(component.errorString()));
        gesture = window->property("gesture").value<DoubleTapGesture *>();
        check(waitUntil([this] { return gesture->height() == 300; }), "the window is laid out");
    }
    int doubles() const { return window->property("doubles").toInt(); }
    int taps() const { return window->property("taps").toInt(); }
    qreal scrolled() const { return window->property("list").value<QQuickItem *>()->property("contentY").toReal(); }
    // Moves fingers on the gesture's item; lifts those left out.
    void touch(const Fingers &next) {
        static QPointingDevice *screen = QTest::createTouchDevice();
        QList<QEventPoint> points;
        const auto add = [&](int id, QEventPoint::State state, QPointF at) {
            const QPointF position = gesture->mapToScene(at);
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
    // Two fingers down together and up together.
    void tapTwo(QPointF at = {100, 100}) {
        touch({{0, at}, {1, at + QPointF(60, 0)}});
        touch({});
    }
    void sendPen(QEvent::Type type) {
        const Qt::MouseButtons held = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
        QTabletEvent event(type, &pen, {20, 300}, {20, 300}, 0.5, 0, 0, 0, 0, 0, Qt::NoModifier, Qt::LeftButton, held);
        QCoreApplication::sendEvent(window.get(), &event);
    }
};

void tapping() {
    Page page;
    page.tapTwo();
    check(page.doubles() == 0, "one tap of two fingers does nothing");
    page.tapTwo({120, 200});
    check(page.doubles() == 1 && page.taps() == 0, "a second one is a double tap, and the list gets neither");
    page.tapTwo();
    check(page.doubles() == 1, "a third tap starts over");
    page.tapTwo();
    check(page.doubles() == 2, "and a fourth is the next double tap");

    page.touch({{0, {100, 100}}});
    page.touch({{0, {100, 100}}, {1, {160, 100}}});
    page.touch({{1, {160, 100}}});
    page.touch({});
    page.tapTwo();
    check(page.doubles() == 3, "fingers need not land or lift together");
    QTest::qWait(page.interval + 100);
    page.touch({{0, {50, 50}}});
    page.touch({});
    check(page.taps() == 1, "the next finger taps the list again");
}

void spoiling() {
    Page page;
    page.touch({{0, {50, 50}}});
    page.touch({});
    check(page.taps() == 1, "one finger taps the list");
    QTest::qWait(page.interval + 100);
    page.tapTwo();
    QTest::qWait(page.interval + 100);
    page.tapTwo();
    check(page.doubles() == 0, "a tap that comes too late is a first tap");
    QTest::qWait(page.interval + 100);

    page.touch({{0, {100, 100}}, {1, {160, 100}}});
    QTest::qWait(page.interval + 100);
    page.touch({});
    page.tapTwo();
    check(page.doubles() == 0, "resting fingers are no tap");
    QTest::qWait(page.interval + 100);

    page.tapTwo();
    page.touch({{0, {50, 50}}});
    page.touch({});
    page.tapTwo();
    check(page.doubles() == 0, "one finger between them starts over");
    QTest::qWait(page.interval + 100);

    page.tapTwo();
    page.touch({{0, {100, 100}}, {1, {160, 100}}, {2, {200, 200}}});
    page.touch({});
    check(page.doubles() == 0, "three fingers are no tap");
    QTest::qWait(page.interval + 100);

    page.tapTwo();
    page.touch({{0, {150, 250}}, {1, {200, 250}}});
    for (const qreal y : {230, 200, 170, 150})
        page.touch({{0, {150, y}}, {1, {200, y}}});
    page.touch({});
    check(page.doubles() == 0 && page.scrolled() > 0, "fingers that move scroll the list");
    QTest::qWait(page.interval + 100);

    page.tapTwo({100, -50});
    page.tapTwo({100, -50});
    check(page.doubles() == 0, "fingers beside the item are no tap");
}

void straying() {
    Page page;
    for (int tap = 0; tap < 2; ++tap) {
        page.touch({{0, {100, 100}}});
        page.touch({{1, {160, 100}}});
        page.touch({});
    }
    check(page.doubles() == 0, "a finger that replaces another is no second finger");
    QTest::qWait(page.interval + 100);

    page.tapTwo();
    page.touch({{0, {100, 100}}, {1, {160, 100}}});
    page.down = {{0, {100, 250}}, {1, {160, 250}}};
    page.touch({});
    check(page.doubles() == 0, "fingers that lift elsewhere are no tap");
    QTest::qWait(page.interval + 100);

    page.tapTwo();
    QTouchEvent cancel(QEvent::TouchCancel, QPointingDevice::primaryPointingDevice());
    QCoreApplication::sendEvent(page.window.get(), &cancel);
    page.tapTwo();
    check(page.doubles() == 0, "a palm that the driver reports starts over");
}

void blocking() {
    Page page;
    page.tapTwo();
    page.sendPen(QEvent::TabletPress);
    page.tapTwo();
    check(page.doubles() == 0, "the pen forgets the first tap, and none starts while it is down");
    page.sendPen(QEvent::TabletRelease);
    page.tapTwo();
    page.tapTwo();
    check(page.doubles() == 1, "new fingers tap once it lifts");
    page.tapTwo();
    page.sendPen(QEvent::TabletPress);
    page.sendPen(QEvent::TabletRelease);
    page.tapTwo();
    check(page.doubles() == 1, "a pen stroke between two taps starts over");
    QTest::qWait(page.interval + 100);
    page.tapTwo();
    page.touch({{0, {100, 100}}, {1, {160, 100}}});
    page.sendPen(QEvent::TabletPress);
    page.sendPen(QEvent::TabletRelease);
    page.touch({});
    check(page.doubles() == 1, "the pen spoils the fingers already down");
    QTest::qWait(page.interval + 100);

    QMetaObject::invokeMethod(page.window->property("popup").value<QObject *>(), "open");
    page.tapTwo({100, 150});
    page.tapTwo({100, 150});
    check(page.doubles() == 1, "a popup keeps the fingers on it");
    QMetaObject::invokeMethod(page.window->property("popup").value<QObject *>(), "close");
    page.gesture->setEnabled(false);
    page.tapTwo();
    page.tapTwo();
    check(page.doubles() == 1, "a disabled item takes no tap");
    page.gesture->setEnabled(true);
    page.tapTwo();
    page.touch({{0, {100, 100}}, {1, {160, 100}}});
    page.gesture->setVisible(false);
    page.touch({});
    page.tapTwo();
    check(page.doubles() == 1, "nor does one hidden while fingers are down, or after");
}

void sharing() {
    Page page;
    QQuickItem *pinch = page.window->property("pinch").value<QQuickItem *>();
    pinch->setEnabled(true);
    page.touch({{0, {100, 100}}, {1, {160, 100}}});
    page.touch({{0, {60, 100}}, {1, {200, 100}}});
    page.touch({});
    pinch->setEnabled(false);
    check(page.scrolled() == 0, "a pinch made later takes its fingers first");
    QTest::qWait(page.interval + 100);
    page.tapTwo();
    page.tapTwo();
    check(page.doubles() == 1, "the taps after it still make a double tap");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    Ink::registerTypes();
    tapping();
    spoiling();
    straying();
    blocking();
    sharing();
    return failures ? 1 : 0;
}

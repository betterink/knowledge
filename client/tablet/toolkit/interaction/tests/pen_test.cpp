#include "InkDesign.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "Toolkit.h"
#include <QtQml/QQmlExtensionPlugin>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QTabletEvent>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickWindow>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

namespace {

using InkPen::Type;

struct Page {
    QPointingDevice pen{"pen",
                        1,
                        QInputDevice::DeviceType::Stylus,
                        QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position,
                        1,
                        1};
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow *window = nullptr;
    QObject *toolbar = nullptr;
    StrokeSurface *ink = nullptr;
    Page() {
        QQmlComponent component(&engine);
        component.setData(R"(import QtQuick
import Ink.Toolkit
import Ink.Strokes
Window {
    width: 900; height: 1200; visible: true
    StrokeSurface {
        id: ink; objectName: "ink"; anchors.fill: parent; enabled: !toolbar.open; covers: toolbar.bar
        penType: toolbar.pen.type; penThickness: toolbar.pen.thickness; penColor: toolbar.pen.color
        eraser: toolbar.erasing ? toolbar.eraser.type : Pen.None; eraserThickness: toolbar.eraser.thickness
    }
    PenToolbar { id: toolbar; objectName: "toolbar"; anchors.fill: parent; onEraseAll: ink.clear() }
})",
                          {});
        root.reset(component.create());
        window = qobject_cast<QQuickWindow *>(root.get());
        check(window, "the toolbar loads: " + component.errorString());
        check(waitUntil([&] { return window && window->isExposed(); }), "the window is laid out");
        toolbar = root->findChild<QObject *>("toolbar");
        ink = root->findChild<StrokeSurface *>("ink");
    }
    // A pen event, then the mouse event Qt makes of one that nobody accepts.
    void send(QEvent::Type type, QPointF at) {
        const bool up = type == QEvent::TabletRelease, move = type == QEvent::TabletMove;
        const Qt::MouseButton button = move ? Qt::NoButton : Qt::LeftButton, held = up ? Qt::NoButton : Qt::LeftButton;
        QTabletEvent event(type, &pen, at, at, up ? 0 : 0.5, 0, 0, 0, 0, 0, Qt::NoModifier, button, held);
        QCoreApplication::sendEvent(window, &event);
        if (event.isAccepted()) return;
        QMouseEvent mouse(up     ? QEvent::MouseButtonRelease
                          : move ? QEvent::MouseMove
                                 : QEvent::MouseButtonPress,
                          at, at, button, held, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &mouse);
    }
    static QQuickItem *named(QQuickItem *item, const QString &name) {
        if (item->objectName() == name) return item;
        for (QQuickItem *child : item->childItems())
            if (QQuickItem *found = named(child, name)) return found;
        return nullptr;
    }
    void tap(const QString &name) {
        window->grabWindow();
        const QQuickItem *item = named(window->contentItem(), name);
        check(item && item->isVisible(), name + " is shown");
        if (!item) return;
        const QPointF at = item->mapToScene({item->width() / 2, item->height() / 2});
        send(QEvent::TabletPress, at);
        send(QEvent::TabletRelease, at);
    }
    bool isOpen() const { return toolbar->property("open").toBool(); }
};

void choosing() {
    Page page;
    if (!page.ink) return;
    page.tap("slot1");
    check(!page.isOpen() && page.ink->property("penType").value<Type>() == Type::Ballpoint,
          "the other pen is chosen without opening the menu");
    check(page.ink->strokeCount() == 0, "a pen on the toolbar leaves no ink");
    page.tap("slot1");
    check(page.isOpen() && !page.ink->isEnabled(), "tapping the chosen pen opens its menu and holds the ink");
    page.tap("type" + QString::number(int(Type::Marker)));
    page.tap("thickness3");
    page.tap("colorRed");
    check(page.isOpen() && page.ink->property("penType").value<Type>() == Type::Marker
              && page.ink->property("penThickness") == 3
              && page.ink->property("penColor").value<QColor>() == QColor("#b33e39"),
          "type, thickness and colour reach the ink");
    page.send(QEvent::TabletPress, {700, 1000});
    page.send(QEvent::TabletRelease, {700, 1000});
    check(!page.isOpen() && page.ink->strokeCount() == 0, "a tap beside the menu closes it without a mark");
    page.send(QEvent::TabletPress, {600, 900});
    page.send(QEvent::TabletMove, {800, 900});
    page.send(QEvent::TabletRelease, {800, 900});
    check(page.window->grabWindow().pixelColor(700, 900) == QColor("#b33e39"), "the next stroke uses the chosen pen");
    page.tap("slot0");
    check(page.ink->property("penType").value<Type>() == Type::MechanicalPencil, "each pen keeps its own choices");
}

void erasing() {
    Page page;
    if (!page.ink) return;
    const auto shade = [&](int x, int y) { return page.window->grabWindow().pixelColor(x, y).lightness(); };
    const auto line = [&](QPointF from, QPointF to) {
        page.send(QEvent::TabletPress, from);
        page.send(QEvent::TabletMove, to);
    };
    page.tap("slot1");
    page.tap("slot1");
    page.tap("thickness3");
    page.tap("slot1");
    line({400, 900}, {800, 900});
    page.send(QEvent::TabletRelease, {800, 900});
    page.tap("slot2");
    line({600, 800}, {600, 1000});
    const int faded = shade(600, 900), band = shade(600, 850);
    check(faded > 100 && faded < band && band < 255, "ink under the eraser fades while the pen is down");
    page.send(QEvent::TabletMove, {600, 800});
    check(shade(600, 900) == faded, "crossing the same place again fades it no further");
    check(shade(500, 900) < 50, "ink beside the eraser stays");
    page.send(QEvent::TabletRelease, {600, 800});
    check(shade(600, 900) == 255 && shade(600, 850) == 255, "the ink goes when the pen lifts");
    check(shade(500, 900) < 50 && shade(700, 900) < 50, "the rest of the stroke stays");
    page.tap("slot2");
    page.tap("eraser2");
    page.tap("slot2");
    line({650, 850}, {750, 850});
    page.send(QEvent::TabletMove, {750, 950});
    page.send(QEvent::TabletMove, {650, 950});
    check(shade(700, 900) < 50, "a selection erases nothing before the pen lifts");
    page.send(QEvent::TabletRelease, {650, 850});
    check(shade(700, 900) == 255 && shade(500, 900) < 50, "a selection erases what it encircles");
    page.tap("slot2");
    page.tap("eraseAll");
    check(!page.isOpen() && shade(500, 900) == 255, "erasing all strokes clears the page and closes the menu");
}

void destroying() {
    StrokeSurface ink;
    auto covers = ink.covers();
    auto cover = std::make_unique<QQuickItem>();
    covers.append(&covers, cover.get());
    check(covers.at(&covers, 0) == cover.get(), "a cover is kept");
    cover.reset();
    check(!covers.at(&covers, 0), "a destroyed cover is forgotten");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    Ink::registerTypes();
    choosing();
    erasing();
    destroying();
    return failures ? 1 : 0;
}

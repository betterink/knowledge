#include "InkDesign.h"
#include "PenStroke.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QTimer>
#include <QtGui/QMouseEvent>
#include <QtGui/QStyleHints>
#include <QtGui/QTabletEvent>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

namespace {

using InkPen::Eraser, InkPen::EraserStyle, InkPen::Style, InkPen::Type;

// Holds the settings as an app does.
class Tools : public QObject {
    Q_OBJECT
    Q_PROPERTY(InkPen::Style pen MEMBER pen NOTIFY changed)
    Q_PROPERTY(InkPen::EraserStyle eraser MEMBER eraser NOTIFY changed)
public:
    Style pen{Type::Fineliner, 1, QColor(10, 20, 30, 40)};
    EraserStyle eraser;
signals:
    void changed();
};

struct Menus {
    QPointingDevice pen{"pen",
                        1,
                        QInputDevice::DeviceType::Stylus,
                        QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position,
                        1,
                        1};
    Tools tools;
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow *window = nullptr;
    Menus() {
        QQmlComponent component(&engine);
        component.setData(R"(import QtQuick
import Ink.Strokes
Window {
    id: root
    required property var tools
    property int below: 0
    property int erasedAll: 0
    readonly property var toolbarColor: toolbar.pen.color
    width: 600; height: 800; visible: true
    MouseArea { anchors.fill: parent; onPressed: ++root.below; onReleased: ++root.below }
    TapHandler { onTapped: ++root.below }
    PenMenu { objectName: "penMenu"; unit: 1; pen: root.tools.pen; onPicked: pen => root.tools.pen = pen }
    EraserMenu {
        objectName: "eraserMenu"; x: 300; unit: 1; eraser: root.tools.eraser
        onPicked: eraser => root.tools.eraser = eraser
        onEraseAll: ++root.erasedAll
    }
    PenToolbar {
        id: toolbar; objectName: "toolbar"; y: 600; width: 300; height: 200; unit: 0.3; open: true
        pens: [{ color: "red" }, { color: "black" }, {}].map(pen => Object.assign({ type: Pen.Ballpoint, thickness: 2 }, pen))
    }
})",
                          {});
        root.reset(component.createWithInitialProperties({{"tools", QVariant::fromValue(&tools)}}));
        window = qobject_cast<QQuickWindow *>(root.get());
        check(window, "the menus load: " + component.errorString());
        check(waitUntil([&] { return window && window->isExposed(); }), "the window is laid out");
    }
    static QQuickItem *named(QQuickItem *item, const QString &name) {
        if (item->objectName() == name) return item;
        for (QQuickItem *child : item->childItems())
            if (QQuickItem *found = named(child, name)) return found;
        return nullptr;
    }
    QStringList chosen(const QString &menu) const {
        QStringList names;
        QList<QQuickItem *> items{named(window->contentItem(), menu)};
        for (qsizetype i = 0; i < items.size(); ++i) {
            if (items[i]->property("chosen").toBool()) names.append(items[i]->objectName());
            items.append(items[i]->childItems());
        }
        names.sort();
        return names;
    }
    void press(QPointF at, bool down, const QPointingDevice *device) {
        QMouseEvent mouse(down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, at, at, Qt::LeftButton,
                          down ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier, device);
        QCoreApplication::sendEvent(window, &mouse);
    }
    void click(QPointF at) {
        for (const bool down : {true, false})
            press(at, down, QPointingDevice::primaryPointingDevice());
    }
    // Pen events, then the mouse events Qt makes of those that nobody accepts.
    void tap(QPointF at) {
        for (const bool down : {true, false}) {
            QTabletEvent tablet(down ? QEvent::TabletPress : QEvent::TabletRelease, &pen, at, at, down ? 0.5 : 0, 0, 0,
                                0, 0, 0, Qt::NoModifier, Qt::LeftButton, down ? Qt::LeftButton : Qt::NoButton);
            QCoreApplication::sendEvent(window, &tablet);
            if (!tablet.isAccepted()) press(at, down, &pen);
        }
    }
    void tap(const QString &menu, const QString &name) {
        window->grabWindow(); // Lays the menus out.
        const QQuickItem *item = named(named(window->contentItem(), menu), name);
        check(item && item->isVisible(), name + " is shown");
        if (item) tap(item->mapToScene({item->width() / 2, item->height() / 2}));
    }
};

void choosing() {
    Menus menus;
    if (!menus.window) return;
    const Tools &tools = menus.tools;
    menus.tap("penMenu", "type" + QString::number(int(Type::Marker)));
    check(tools.pen == Style{Type::Marker, 1, QColor(10, 20, 30, 40)}, "a tap on a pen changes its type alone");
    menus.tap("penMenu", "thickness3");
    menus.tap("penMenu", "colorRed");
    check(tools.pen == Style{Type::Marker, 3, "#b33e39"}, "taps change the thickness and the colour");
    check(menus.chosen("penMenu") == QStringList{"colorRed", "thickness3", "type2"}, "the menu marks the app's pen");
    menus.tap("eraserMenu", "thickness1");
    check(tools.eraser == EraserStyle{Eraser::Rubber, 1}, "a tap changes the eraser's thickness");
    menus.tap("eraserMenu", "eraser2");
    check(tools.eraser == EraserStyle{Eraser::Selection, 1}, "a tap changes the kind of eraser");
    check(menus.chosen("eraserMenu") == QStringList{"eraser2", "thickness1"}, "the menu marks the app's eraser");
    check(!Menus::named(Menus::named(menus.window->contentItem(), "eraserMenu"), "thickness1")->isVisible(),
          "the selection eraser offers no thickness");
    menus.tap("eraserMenu", "eraseAll");
    check(menus.root->property("erasedAll") == 1, "erasing all strokes is reported once");
    const QQuickItem *eraseAll = Menus::named(menus.window->contentItem(), "eraseAll");
    // The label's last letter, and two corners of the grey.
    for (const QPointF at : {QPointF(186, 30), QPointF(-16, 2), QPointF(196, 66)})
        menus.tap(eraseAll->mapToScene(at));
    check(menus.root->property("erasedAll") == 4, "all that turns grey erases all strokes");
    check(menus.root->property("below") == 0, "choices do not reach what lies below");
    menus.tap("toolbar", "type2");
    menus.tap("toolbar", "thickness1");
    // The hidden eraser menu marks its own two.
    check(menus.chosen("toolbar") == QStringList{"eraser1", "slot0", "thickness1", "thickness3", "type2"}
              && menus.root->property("toolbarColor") == QString("red"),
          "a new type and thickness leave the toolbar's colour as the app wrote it");
    menus.tap("toolbar", "colorRed");
    check(menus.root->property("toolbarColor") == QString("#b33e39"), "the toolbar still reports a colour by name");
    menus.tap("toolbar", "slot1");
    menus.tap("toolbar", "slot1");
    check(menus.chosen("toolbar").contains("colorBlack") && menus.root->property("toolbarColor") == QString("black"),
          "the toolbar marks the swatch of a pen the app wrote as black");
    menus.tap("toolbar", "slot2");
    menus.tap("toolbar", "slot2");
    menus.tap("toolbar", "type2");
    check(!menus.root->property("toolbarColor").isValid(), "a new type adds no colour to a pen without one");
    menus.tap("toolbar", "colorBlack");
    check(menus.root->property("toolbarColor") == QString("#000000"), "a pen without a colour can be made black");
}

void covering() {
    Menus menus;
    if (!menus.window) return;
    menus.window->grabWindow();
    const auto below = [&] { return menus.root->property("below").toInt(); };
    for (const QString name : {"penMenu", "eraserMenu"}) {
        const QQuickItem *menu = Menus::named(menus.window->contentItem(), name);
        // The heading, an edge and a corner.
        for (const QPointF at : {QPointF(100, 20), QPointF(4, 60), QPointF(menu->width() - 4, menu->height() - 4)}) {
            menus.tap(menu->mapToScene(at));
            menus.click(menu->mapToScene(at));
        }
        check(below() == 0, "a pen or mouse between the choices stays in " + name);
    }
    menus.click({590, 790});
    const int clicked = below();
    menus.tap({590, 790});
    check(clicked > 0 && below() > clicked, "a pen or mouse beside the menus reaches what lies below");
}

void showing() {
    Menus menus;
    if (!menus.window) return;
    // The colours of a choice's corner and its middle.
    const auto look = [&](const QString &menu, const QString &name, bool held = false) {
        menus.window->grabWindow(); // Lays the menus out.
        const QQuickItem *item = Menus::named(Menus::named(menus.window->contentItem(), menu), name);
        const QPointF corner = item->mapToScene({3, 3}), middle = item->mapToScene({30, 30});
        if (held) menus.press(corner, true, QPointingDevice::primaryPointingDevice());
        const QImage image = menus.window->grabWindow();
        if (held) menus.press(corner, false, QPointingDevice::primaryPointingDevice());
        return image.pixelColor(corner.toPoint()).name() + image.pixelColor(middle.toPoint()).name();
    };
    check(look("penMenu", "thickness3") == "#ffffff#000000", "a choice is black on white");
    check(look("penMenu", "thickness3", true) == "#ebebeb#000000", "a pressed choice is black on grey");
    check(look("penMenu", "thickness3") == "#ebebeb#000000", "the chosen one is black on grey");
    check(look("eraserMenu", "eraseAll", true).startsWith("#ebebeb"), "erasing all strokes is grey while pressed");
    check(look("eraserMenu", "eraseAll").startsWith("#ffffff"), "and white again after");
    const QImage image = menus.window->grabWindow();
    const auto pixel = [&](const QString &name, QPointF at) {
        return image.pixelColor(Menus::named(menus.window->contentItem(), name)->mapToScene(at).toPoint()).name();
    };
    check(pixel("colorWhite", {30, 11}) == "#000000" && pixel("colorYellow", {30, 11}) == "#f7e851",
          "only the white dot has an outline");
    check(pixel("penMenu", {0, 300}) == "#000000" && pixel("eraserMenu", {0, 300}) == "#000000",
          "each menu has a border over its choices");
}

void holding() {
    QGuiApplication::styleHints()->setMousePressAndHoldInterval(1);
    Menus menus;
    if (!menus.window) return;
    menus.window->grabWindow(); // Lays the menus out.
    const QPointF at = Menus::named(menus.window->contentItem(), "type2")->mapToScene({30, 30});
    menus.press(at, true, &menus.pen);
    bool passed = false;
    QTimer::singleShot(5, [&] { passed = true; });
    waitUntil([&] { return passed; });
    menus.press(at, false, &menus.pen);
    check(menus.tools.pen.type == Type::Marker, "a choice held past a long press is picked");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    choosing();
    covering();
    showing();
    holding();
    return failures ? 1 : 0;
}

#include "menu_test.moc"

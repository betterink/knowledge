#pragma once
#include "SceneStore.h"
#include "SceneView.h"
#include "TabletNavigation.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtGui/QMouseEvent>
#include <QtGui/QTabletEvent>
#include <QtGui/qtestsupport_gui.h>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <memory>

// An item whose pen is routed as in the app.
struct PenPage {
    QPointingDevice pen{"pen",
                        1,
                        QInputDevice::DeviceType::Stylus,
                        QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure,
                        1,
                        1};
    bool isDiskFull = false;
    excalidraw::SceneStore store{fixture(), [this](const excalidraw::Scene &) { return !isDiskFull; }};
    QQuickWindow window;
    TabletNavigation navigation{&window, nullptr};
    QQmlEngine engine;
    std::unique_ptr<QQuickItem> root;

    explicit PenPage(const QString &type) {
        window.resize(900, 1200);
        // As left by an earlier visit.
        store.select({480, 60}, 1);
        QQmlComponent component(&engine);
        component.loadFromModule("Ink.Excalidraw", type);
        root.reset(qobject_cast<QQuickItem *>(component.createWithInitialProperties(
            {{"store", QVariant::fromValue(&store)}, {"width", 900}, {"height", 1200}})));
        if (!root) qFatal("%s", qPrintable(component.errorString()));
        root->setParentItem(window.contentItem());
        window.show();
        check(waitUntil([this] { return window.contentItem()->width() == 900; }), "the window is laid out");
        window.grabWindow();
    }
    static excalidraw::Scene fixture() {
        QFile file(FIXTURE);
        if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
        return excalidraw::parseScene(QString::fromUtf8(file.readAll())).value();
    }
    excalidraw::SceneView *view() const { return root->findChild<excalidraw::SceneView *>(); }
    void send(QEvent::Type type, QPointF at, qreal pressure = 0.5) {
        const auto button = type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton;
        const Qt::MouseButtons held = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
        QTabletEvent event(type, &pen, at, at, pressure, 0, 0, 0, 0, 0, Qt::NoModifier, button, held);
        event.ignore();
        QCoreApplication::sendEvent(&window, &event);
        if (event.isAccepted()) return;
        // Qt makes a mouse event of one that nobody takes.
        QMouseEvent mouse(type == QEvent::TabletPress  ? QEvent::MouseButtonPress
                          : type == QEvent::TabletMove ? QEvent::MouseMove
                                                       : QEvent::MouseButtonRelease,
                          at, at, button, held, Qt::NoModifier);
        // Also sets where the press was.
        mouse.setTimestamp(event.timestamp());
        QCoreApplication::sendEvent(&window, &mouse);
    }
    void press(const QList<QPointF> &path) {
        send(QEvent::TabletPress, path.first());
        for (const QPointF at : path.mid(1))
            send(QEvent::TabletMove, at);
    }
    void lift(QPointF at) { send(QEvent::TabletRelease, at, 0); }
    void stroke(const QList<QPointF> &path) {
        press(path);
        lift(path.last());
    }
    void touch(QEventPoint::State state, QPointF at) { touch(state, QList{at}); }
    void touch(QEventPoint::State state, const QList<QPointF> &fingers) {
        static QPointingDevice *screen = QTest::createTouchDevice();
        QList<QEventPoint> points;
        for (const QPointF at : fingers)
            points.append(QEventPoint(int(points.size()), state, at, window.mapToGlobal(at)));
        qt_handleTouchEventv2(&window, screen, points, Qt::NoModifier);
        window.grabWindow();
    }
    QColor pixel(QPoint at) { return window.grabWindow().pixelColor(at); }
    // Undoes the last gesture, which must have been one step.
    void takeBack(const QString &what) {
        const QList<excalidraw::Element> before = fixture().visible();
        check(store.state().undo.size() == 1, what + " is one step");
        store.undo();
        check(store.scene().visible().size() == before.size() && !store.canUndo(), what + " is undone at once");
    }
};

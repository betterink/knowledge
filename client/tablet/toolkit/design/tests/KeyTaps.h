#pragma once
#include "TabletNavigation.h"
#include "TestSupport.h"
#include <QtCore/QMap>
#include <QtGui/QTabletEvent>
#include <QtGui/qtestsupport_gui.h>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <memory>

// A window whose pen is routed as in the app.
struct KeyTaps {
    using Fingers = QMap<int, QPointF>;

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

    explicit KeyTaps(const char *source) {
        QQmlComponent component(&engine);
        component.setData(source, QUrl());
        window.reset(qobject_cast<QQuickWindow *>(component.create()));
        if (!window) qFatal("%s", qPrintable(component.errorString()));
        (new TabletNavigation(window.get(), nullptr))->setParent(window.get());
        check(waitUntil([this] { return window->contentItem()->height() == window->height(); }), "it is laid out");
        window->grabWindow();
    }
    QString log() const { return window->property("log").toString(); }
    // What was logged since the last call.
    QString taken() const {
        const QString text = log();
        window->setProperty("log", QString());
        return text;
    }
    QList<QQuickItem *> keys() const { return keysIn(window->contentItem()); }
    QPointF at(const QString &text) const {
        for (const QQuickItem *key : keys())
            if (key->property("text") == text) return key->mapToScene({key->width() / 2, key->height() / 2});
        qFatal("There is no %s key", qPrintable(text));
    }
    void send(QEvent::Type type, QPointF position) {
        const auto button = type == QEvent::TabletMove ? Qt::NoButton : Qt::LeftButton;
        const Qt::MouseButtons held = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
        QTabletEvent event(type, &pen, position, position, 0.5, 0, 0, 0, 0, 0, Qt::NoModifier, button, held);
        QCoreApplication::sendEvent(window.get(), &event);
    }
    void tap(QPointF position) {
        send(QEvent::TabletPress, position);
        send(QEvent::TabletRelease, position);
    }
    void tap(const QStringList &names) {
        for (const QString &name : names)
            tap(at(name));
    }
    // Taps the key of each character.
    void type(const QString &text) { tap(text.split("", Qt::SkipEmptyParts)); }
    // Moves the fingers here and lifts those left out.
    void touch(const Fingers &next) {
        static QPointingDevice *screen = QTest::createTouchDevice();
        QList<QEventPoint> points;
        for (auto [id, position] : next.asKeyValueRange())
            points.append(QEventPoint(id, down.contains(id) ? QEventPoint::Updated : QEventPoint::Pressed, position,
                                      window->mapToGlobal(position)));
        for (auto [id, position] : down.asKeyValueRange())
            if (!next.contains(id))
                points.append(QEventPoint(id, QEventPoint::Released, position, window->mapToGlobal(position)));
        down = next;
        qt_handleTouchEventv2(window.get(), screen, points);
    }

private:
    static QList<QQuickItem *> keysIn(QQuickItem *item) {
        if (!item->isVisible()) return {};
        QList<QQuickItem *> found;
        if (item->inherits("QQuickAbstractButton")) found << item;
        for (QQuickItem *child : item->childItems())
            found << keysIn(child);
        return found;
    }
};

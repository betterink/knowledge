#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QQuickItem>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlComponent>
#include <QtCore/QDebug>
#include <memory>

// Where a point of the rotated frame appears in the window.
static QPointF toWindow(QPointF point, int quarterTurns, QSizeF window) {
    switch (quarterTurns) {
    case 1: return {window.width() - point.y(), point.x()};
    case 2: return {window.width() - point.x(), window.height() - point.y()};
    case 3: return {point.y(), window.height() - point.x()};
    default: return point;
    }
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(
        "import QtQuick\nimport QtQuick.Templates as T\nimport \"qrc:/toolkit\"\n"
        "Window {\n"
        "    width: 300; height: 400; visible: true\n"
        "    property alias surface: surface\n"
        "    property alias popup: popup\n"
        "    RotatedSurface {\n"
        "        id: surface\n"
        "        property string hit\n"
        "        MouseArea { width: 100; height: 50; onClicked: surface.hit = \"content\" }\n"
        "        T.Popup {\n"
        "            id: popup; parent: T.Overlay.overlay; x: 150; y: 100; width: 100; height: 50; modal: true\n"
        "            contentItem: MouseArea { onClicked: surface.hit = \"popup\" }\n"
        "        }\n"
        "    }\n"
        "}",
        QUrl());
    std::unique_ptr<QObject> object(component.create());
    auto *windowObject = qobject_cast<QQuickWindow *>(object.get());
    if (!windowObject) {
        qWarning() << component.errors();
        return 1;
    }
    QQuickWindow &window = *windowObject;
    auto *surface = window.property("surface").value<QQuickItem *>();
    auto *popup = window.property("popup").value<QObject *>();
    app.processEvents();
    const auto tap = [&](QPointF framePoint) {
        const QPointF point = toWindow(framePoint, surface->property("quarterTurns").toInt(), window.size());
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, point, point, Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        }
        app.processEvents();
        return surface->property("hit").toString();
    };
    const auto check = [&](int turns) {
        const bool landscape = turns % 2;
        if (surface->property("quarterTurns").toInt() != turns || surface->property("landscape").toBool() != landscape
            || surface->width() != (landscape ? window.height() : window.width()))
            return 2;
        surface->setProperty("hit", QString());
        if (tap({50, 25}) != "content") return 3;
        QMetaObject::invokeMethod(popup, "open");
        app.processEvents();
        if (tap({200, 125}) != "popup") return 4;
        // A press outside the modal popup closes it without reaching the content.
        surface->setProperty("hit", QString());
        if (tap({50, 25}) != "" || popup->property("visible").toBool()) return 5;
        return 0;
    };
    for (int turns = 0; turns < 4; ++turns) {
        if (const int failure = check(turns)) {
            qWarning() << "Quarter turn" << turns << "failed check" << failure;
            return failure;
        }
        QMetaObject::invokeMethod(surface, "rotate");
        app.processEvents();
    }
    // Popups keep following the frame after a window resize.
    QMetaObject::invokeMethod(surface, "rotate");
    window.resize(320, 420);
    app.processEvents();
    if (const int failure = check(1)) {
        qWarning() << "Resized window failed check" << failure;
        return 10 + failure;
    }
    // Qt resets the overlay like this whenever the window resizes.
    auto *overlay = surface->property("overlay").value<QQuickItem *>();
    overlay->setPosition({0, 0});
    overlay->setSize(window.size());
    if (const int failure = check(1)) {
        qWarning() << "Reset overlay failed check" << failure;
        return 20 + failure;
    }
    qInfo() << "PASS: content and modal popup input in all quarter turns, after resize and overlay reset";
    return 0;
}

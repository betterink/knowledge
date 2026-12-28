#include "AppSchema.h"
#include "InkDesign.h"
#include "PairingFixtures.h"
#include "PairingStore.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtGui/QMouseEvent>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <algorithm>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

namespace {

QList<QQuickItem *> descendants(QQuickItem *item) {
    QList<QQuickItem *> all;
    for (QQuickItem *child : item->childItems())
        all << child << descendants(child);
    return all;
}

// The Pairing Screen of a device near a Core.
struct Screen {
    QString error;
    std::unique_ptr<Database> db = Database::open(":memory:", AppSchema::migrations, &error);
    ConnectionStore connections{*db};
    DiscoveredInstances instances;
    PairingStore store{connections, 1000};
    SecureCore core{"genuine"};
    bool paired = false;
    QQmlEngine engine;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> item;
    Screen() {
        QObject::connect(&store, &PairingStore::paired, &store, [this] { paired = true; });
        QQmlComponent component(&engine);
        component.setData("import KnowledgeApp\nPairingScreen {}", QUrl());
        item.reset(qobject_cast<QQuickItem *>(component.createWithInitialProperties(
            {{"store", QVariant::fromValue(&store)}, {"instances", QVariant::fromValue(&instances)}})));
        if (!item) qFatal() << component.errors();
        window.resize(900, 1200);
        item->setParentItem(window.contentItem());
        item->setSize({900, 1200});
        window.show();
    }
    QQuickItem *labelled(const QString &text) const {
        for (QQuickItem *each : descendants(item.get()))
            if (each->isVisible() && each->property("text").toString() == text) return each;
        return nullptr;
    }
    bool showing(const QString &part) const {
        const auto items = descendants(item.get());
        return std::any_of(items.begin(), items.end(), [&](const QQuickItem *each) {
            return each->isVisible() && each->property("text").toString().contains(part);
        });
    }
    bool shows(const QString &part) const {
        return waitUntil([&] { return !store.busy() && showing(part); });
    }
    // Taps the control labelled text after a frame lays it out.
    bool tap(const QString &text) {
        if (!waitUntil([&] { return !store.busy() && labelled(text); }) || window.grabWindow().isNull()) return false;
        const QQuickItem *target = labelled(text);
        const QPointF at = target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
        QMouseEvent down(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &down);
        QCoreApplication::sendEvent(&window, &up);
        return true;
    }
    bool type(const QString &keys) {
        return std::all_of(keys.begin(), keys.end(), [&](QChar key) { return tap(key); });
    }
    void answer(int status, const QByteArray &body = {}) {
        core.answer = [=](const CoreRequest &) { return CoreAnswer{status, body}; };
    }
    void grant(qint64 lifetimeMs) {
        core.answer = [=](const CoreRequest &) {
            const qint64 expiry = QDateTime::currentMSecsSinceEpoch() + lifetimeMs;
            return CoreAnswer{200, "{\"request_id\":\"r1\",\"expires_at\":" + QByteArray::number(expiry) + "}"};
        };
    }
};

void list(Screen &screen) {
    check(screen.shows("Searching this network") && !screen.labelled("Back"), "an empty list says it searches");
    check(screen.shows("Not listed?"), "an empty list says that an address can be typed");
    check(screen.type("127x") && screen.tap("Delete") && screen.type(".0.0.1:1") && screen.shows("127.0.0.1:1")
              && screen.tap("Connect") && screen.shows("Couldn't connect to 127.0.0.1.\n127.0.0.1:1: "),
          "a typed address that cannot be reached is shown with its error");
    advertise(screen.instances, "Desk", screen.core.instanceId, screen.core.server.serverPort());
    check(screen.shows(screen.core.address()) && !screen.showing("Searching this network"),
          "a discovered instance is listed with its address");
    check(screen.showing("Not listed?"), "a list of other instances still says that an address can be typed");
}

void approval(Screen &screen) {
    check(screen.tap("Desk") && screen.shows("5c9f 7bf0 4b35 1a1f") && screen.showing("I have a code"),
          "a chosen instance shows its fingerprint and both methods");
    screen.grant(1000);
    check(screen.tap("Request approval") && screen.shows("Approve this tablet"), "a request awaits approval");
    check(screen.shows("The request expired") && screen.showing("Continue"), "an expired request can still continue");
    screen.grant(300000);
    check(screen.tap("Request again") && screen.shows("Approve this tablet") && !screen.showing("Request again"),
          "an expired request can be repeated");
    check(screen.tap("Continue") && screen.shows("5c9f 7bf0 4b35 1a1f") && screen.tap("They differ")
              && screen.shows("no code was sent") && screen.labelled("Desk") && screen.core.requests.size() == 2,
          "a rejected fingerprint returns to the list and sends no code");
}

void code(Screen &screen) {
    check(screen.tap("Desk") && screen.tap("I have a code") && screen.tap("They match") && screen.type("ABCD123")
              && screen.tap("Pair") && screen.core.requests.size() == 2,
          "an incomplete code is not sent");
    screen.answer(401);
    check(screen.type("5") && screen.shows("ABCD-1235") && screen.tap("Pair") && screen.shows("wrong or has expired"),
          "a wrong code is an error");
    screen.answer(429);
    check(screen.tap("Delete") && screen.type("4") && screen.tap("Pair") && screen.shows("Too many wrong codes")
              && screen.showing("Request approval"),
          "an invalidated code returns to the methods");
    screen.answer(200, R"({"instance_id":"i","device_id":"d","token":"device-token"})");
    check(screen.tap("I have a code") && screen.tap("They match") && screen.type("WXYZ0789") && screen.tap("Pair")
              && waitUntil([&] { return screen.paired; }) && screen.core.requests.last().body.contains("\"WXYZ-0789\"")
              && screen.connections.list()->first().name == "Desk",
          "the right code pairs and saves the connection");
}

} // namespace

int main(int argc, char **argv) {
    const TestApplication app(argc, argv);
    InkDesign::install(*qGuiApp);
    Screen screen;
    list(screen);
    approval(screen);
    code(screen);
    return failures ? 1 : 0;
}

#include "AppSchema.h"
#include "PairingFixtures.h"
#include "PairingStore.h"
#include "TestSupport.h"
#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace {

using Stage = PairingStore::Stage;
const QString code = "ABCD-1234";

QJsonObject sent(const CoreRequest &request) { return QJsonDocument::fromJson(request.body).object(); }

CoreAnswer receipt(const QString &id, qint64 lifetimeMs = 300000) {
    const QJsonObject json{{"request_id", id}, {"expires_at", QDateTime::currentMSecsSinceEpoch() + lifetimeMs}};
    return {200, QJsonDocument(json).toJson()};
}
const CoreAnswer accepted{200, R"({"instance_id":"reported","device_id":"d1","token":"device-token"})"};

// A device with an empty database, near a genuine Core and an impostor.
struct Tablet {
    QString error;
    std::unique_ptr<Database> db = Database::open(":memory:", AppSchema::migrations, &error);
    ConnectionStore connections{*db};
    DiscoveredInstances instances;
    SecureCore core{"genuine"}, impostor{"impostor"};
    PairingStore store{connections, 1000};
    bool paired = false;
    Tablet() {
        QObject::connect(&store, &PairingStore::paired, &store, [this] { paired = true; });
    }
    bool reaches(Stage stage) const {
        return waitUntil([&] { return !store.busy(); }) && store.stage() == stage;
    }
    // Whether an attempt ended in stage with an error containing part.
    bool fails(Stage stage, const QString &part) const { return reaches(stage) && store.error().contains(part); }
    bool connect() {
        store.chooseAddress(core.address());
        return reaches(Stage::Method);
    }
    bool enterCode() {
        store.proceed();
        store.confirm();
        return reaches(Stage::Entering);
    }
};

// Lets a late answer arrive.
void settle() {
    waitUntil([] { return false; }, 200);
}

void approval() {
    Tablet tablet;
    PairingStore &store = tablet.store;
    const quint16 port = tablet.core.server.serverPort();
    advertise(tablet.instances, "Desk", tablet.core.instanceId, port, {"127.0.0.2", "127.0.0.1"});
    store.redeem(code);
    store.choose(tablet.instances.index(0));
    check(tablet.reaches(Stage::Method) && store.name() == "Desk" && store.address() == tablet.core.address()
              && store.fingerprint() == "5c9f7bf04b351a1f",
          "an unreachable address falls back to the next and shows its fingerprint: " + store.error());
    store.redeem(code);
    tablet.core.answer = [](const CoreRequest &) { return receipt("r1"); };
    store.requestApproval();
    check(tablet.reaches(Stage::Awaiting) && !store.expired(), "a request awaits approval: " + store.error());
    store.redeem(code);
    store.proceed();
    store.redeem(code);
    settle();
    check(tablet.core.requests.size() == 1 && tablet.core.requests[0].path == "/pair/request",
          "no code is sent before the fingerprint is confirmed");
    store.confirm();
    tablet.core.answer = [](const CoreRequest &) { return CoreAnswer{401, {}}; };
    store.redeem("WRNG-0000");
    check(tablet.fails(Stage::Entering, "wrong") && !tablet.paired, "a wrong code can be corrected in place");
    tablet.core.answer = [](const CoreRequest &) { return accepted; };
    store.redeem(code);
    check(waitUntil([&] { return tablet.paired; }) && tablet.core.requests.size() == 3, "the right code pairs");
    const QJsonObject device = sent(tablet.core.requests[0])["device"].toObject();
    const QJsonObject redeemed = sent(tablet.core.requests[2]);
    check(tablet.core.requests[2].path == "/pair" && redeemed["code"] == code && redeemed["request_id"] == "r1"
              && redeemed["device"] == device && !device["name"].toString().isEmpty()
              && !device["info"].toString().isEmpty(),
          "the approved request and device are sent with the code");
    const auto saved = tablet.connections.list();
    check(saved && saved->size() == 1 && saved->first().instanceId == tablet.core.instanceId
              && saved->first().name == "Desk" && saved->first().token == "device-token"
              && saved->first().deviceInfo == device["info"].toString()
              && saved->first().endpoints
                     == QStringList{"https://" + tablet.core.address(), QString("https://127.0.0.2:%1").arg(port)},
          "the connection is saved with the reached address first");
}

void existingCode() {
    Tablet tablet;
    check(tablet.connect() && tablet.enterCode(), "a typed address needs no approval");
    tablet.core.answer = [&](const CoreRequest &) {
        tablet.store.back();
        check(tablet.store.busy() && tablet.store.stage() == Stage::Entering, "a sent code cannot be cancelled");
        return accepted;
    };
    tablet.store.redeem(code);
    check(waitUntil([&] { return tablet.paired; }) && sent(tablet.core.requests[0])["request_id"].isNull(),
          "an existing code is sent without a request");
    const auto saved = tablet.connections.list();
    check(saved && saved->first().name == "127.0.0.1"
              && saved->first().endpoints == QStringList{"https://" + tablet.core.address()},
          "a typed address names the connection");
}

void impostors() {
    Tablet tablet;
    advertise(tablet.instances, "Trap", tablet.core.instanceId, tablet.impostor.server.serverPort());
    tablet.store.choose(tablet.instances.index(0));
    check(tablet.fails(Stage::Choosing, tablet.impostor.address()), "another certificate than advertised is refused");
    advertise(tablet.instances, "Desk", tablet.core.instanceId, tablet.core.server.serverPort());
    tablet.store.choose(tablet.instances.index(1));
    check(tablet.reaches(Stage::Method) && tablet.store.address() == tablet.core.address()
              && tablet.store.name() == "Desk",
          "an impostor advertising the same ID is passed over");
    advertise(tablet.instances, "Blank", "", tablet.impostor.server.serverPort());
    tablet.store.back();
    tablet.store.choose(tablet.instances.index(2));
    check(tablet.fails(Stage::Choosing, "Blank"), "an advertisement without an ID is refused");
    check(tablet.connect(), "the genuine Core answers");
    tablet.core.present("impostor");
    tablet.store.requestApproval();
    check(tablet.fails(Stage::Method, tablet.core.address()), "a certificate swapped after the probe is refused");
    check(tablet.enterCode(), "the shown fingerprint is confirmed");
    tablet.store.redeem(code);
    check(tablet.fails(Stage::Entering, tablet.core.address()) && tablet.core.requests.isEmpty()
              && tablet.impostor.requests.isEmpty(),
          "an impostor receives neither a request nor a code");
}

void cancelling() {
    Tablet tablet;
    PairingStore &store = tablet.store;
    store.chooseAddress(tablet.core.address());
    store.back();
    settle();
    check(store.stage() == Stage::Choosing && !store.busy(), "a cancelled connection changes nothing later");
    check(tablet.connect(), "the same address connects again");
    tablet.core.answer = [&](const CoreRequest &) {
        store.back();
        return receipt("late");
    };
    store.requestApproval();
    check(waitUntil([&] { return !tablet.core.requests.isEmpty(); }), "a request arrives");
    settle();
    check(store.stage() == Stage::Choosing && !store.busy(), "a cancelled request's answer changes nothing");
    check(tablet.connect(), "it connects after cancelling");
    store.proceed();
    store.reject();
    check(store.stage() == Stage::Choosing && !store.error().isEmpty() && tablet.core.requests.size() == 1,
          "a rejected fingerprint returns to the list unsent");
    store.confirm();
    check(store.stage() == Stage::Choosing, "a rejected fingerprint cannot be confirmed");
}

void expiry() {
    Tablet tablet;
    PairingStore &store = tablet.store;
    tablet.connect();
    tablet.core.answer = [](const CoreRequest &) { return receipt("r1", 100); };
    store.requestApproval();
    check(waitUntil([&] { return store.expired(); }), "a request expires");
    store.proceed();
    check(store.stage() == Stage::Confirming, "an expired request's code can still be entered");
    store.back();
    check(store.expired(), "going back returns to the expired request");
    tablet.core.answer = [](const CoreRequest &) { return receipt("r2"); };
    store.requestApproval();
    check(tablet.reaches(Stage::Awaiting) && !store.expired() && tablet.enterCode(), "expiry offers a new request");
    tablet.core.answer = [](const CoreRequest &) { return CoreAnswer{429, {}}; };
    store.redeem(code);
    check(tablet.fails(Stage::Method, "again") && sent(tablet.core.requests.last())["request_id"] == "r2",
          "an invalidated code returns to the methods");
    store.requestApproval();
    check(tablet.fails(Stage::Method, "Too many requests"), "a limited request can be repeated");
    tablet.core.answer = [](const CoreRequest &) { return CoreAnswer{200, "{}"}; };
    store.requestApproval();
    check(tablet.fails(Stage::Method, tablet.core.address()), "a malformed receipt is an error");
    store.proceed();
    store.confirm();
    store.redeem(code);
    check(tablet.fails(Stage::Entering, tablet.core.address())
              && sent(tablet.core.requests.last())["request_id"].isNull(),
          "an invalidated code's request is forgotten");
}

void addresses() {
    Tablet tablet;
    for (const auto &[typed, address] :
         {std::pair("127.0.0.2", "127.0.0.2:8080"), {" Core.Local:81 ", "core.local:81"}}) {
        tablet.store.chooseAddress(typed);
        check(tablet.store.busy() && tablet.store.address() == address, QString("connects to %1").arg(typed));
        tablet.store.back();
    }
    for (const QString typed : {"", ":", "a:", "a:0", "a:65536", "a:b", "a:1:2", "a b", "a/b", "me@a", "http://a",
                                "::1", "[::1]:80", "10.1", "a..b"}) {
        tablet.store.chooseAddress(typed);
        check(!tablet.store.busy() && !tablet.store.error().isEmpty(), QString("refuses the address '%1'").arg(typed));
    }
    const QString closed = tablet.core.address();
    tablet.core.server.close();
    tablet.store.chooseAddress(closed);
    check(tablet.fails(Stage::Choosing, closed), "an unreachable address is shown with its error");
}

void unsaved() {
    Tablet tablet;
    check(tablet.connect() && tablet.enterCode() && tablet.db->exec("DROP TABLE connection"), "the database breaks");
    tablet.core.answer = [](const CoreRequest &) { return accepted; };
    tablet.store.redeem(code);
    check(tablet.fails(Stage::Method, "save") && !tablet.paired, "a connection that cannot be saved is an error");
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    approval();
    existingCode();
    impostors();
    cancelling();
    expiry();
    addresses();
    unsaved();
    return failures ? 1 : 0;
}

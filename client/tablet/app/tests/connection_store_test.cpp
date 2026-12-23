#include "ConnectionStore.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include <QtCore/QTemporaryDir>
#include <tuple>

namespace {

const Connection home{"aa11",
                      "Home",
                      QByteArray("home\0token", 10),
                      "Paper Pro",
                      {"https://10.0.0.2:8080", "https://home.local:8080", "https://10.0.0.1:8080"}};
const Connection office{"bb22", "Office", "office-token", "Paper Pro 2", {"https://10.1.0.2:8443"}};
const Connection lab{"cc33", "Lab", "lab-token", "", {"https://10.2.0.2:8080"}};

bool same(const QList<Connection> &actual, const QList<Connection> &expected) {
    const auto fields = [](const Connection &connection) {
        return std::tie(connection.instanceId, connection.name, connection.token, connection.deviceInfo,
                        connection.endpoints);
    };
    return std::equal(actual.begin(), actual.end(), expected.begin(), expected.end(),
                      [&](const Connection &a, const Connection &b) { return fields(a) == fields(b); });
}

// A database file that outlives each connection to it.
struct Disk {
    QTemporaryDir directory;
    std::unique_ptr<Database> open(const QStringList &migrations = VaultQueries::migrations) const {
        QString error;
        auto db = Database::open(directory.filePath("knowledge.db"), migrations, &error);
        if (!db) qFatal("%s", qPrintable(error));
        return db;
    }
};

void expect(ConnectionStore &store, const QList<Connection> &expected, const QString &what) {
    const auto connections = store.list();
    check(connections && same(*connections, expected), what);
}

void fill(ConnectionStore &store) {
    for (const Connection &connection : {home, office, lab})
        check(store.save(connection), "saves " + connection.name);
}

void survivesReopening() {
    const Disk disk;
    {
        const auto db = disk.open();
        ConnectionStore store(*db);
        expect(store, {}, "starts empty");
        fill(store);
        check(store.setDefault(lab.instanceId), "sets the default");
    }
    const auto db = disk.open();
    ConnectionStore store(*db);
    expect(store, {lab, home, office}, "every field, endpoint order and the default survive reopening");
}

void choosesTheDefault() {
    const Disk disk;
    const auto db = disk.open();
    ConnectionStore store(*db);
    store.save(home);
    expect(store, {home}, "a single connection is the default");
    store.save(office);
    expect(store, {home, office}, "a second connection keeps the first as default");
    check(store.setDefault(office.instanceId), "sets the default");
    expect(store, {office, home}, "setDefault puts the connection first");
    store.save(lab);
    expect(store, {office, home, lab}, "a new connection keeps the chosen default");
}

void removes() {
    const Disk disk;
    const auto db = disk.open();
    ConnectionStore store(*db);
    fill(store);
    check(store.remove(office.instanceId), "removes a connection");
    expect(store, {home, lab}, "deleting a non-default changes nothing else");
    check(store.remove(home.instanceId), "removes the default");
    expect(store, {lab}, "deleting the default promotes another");
    check(store.remove(lab.instanceId), "removes the last connection");
    expect(store, {}, "deleting the last connection leaves none");
}

void updatesInPlace() {
    const Disk disk;
    const auto db = disk.open();
    ConnectionStore store(*db);
    fill(store);
    const Connection moved{
        home.instanceId, "Home 2", "new-token", "Paper Pro 3", {"https://10.9.0.1:1", "https://10.9.0.2:2"}};
    check(store.save(moved), "saves a default again");
    expect(store, {moved, office, lab}, "saving the default again updates it in place");
    const Connection renamed{office.instanceId, "Office 2", office.token, office.deviceInfo, office.endpoints};
    check(store.save(renamed), "saves a non-default again");
    expect(store, {moved, renamed, lab}, "saving a non-default again updates it in place");
}

void refusesNoEndpoint() {
    const Disk disk;
    const auto db = disk.open();
    ConnectionStore store(*db);
    store.save(home);
    check(!store.save({office.instanceId, office.name, office.token, office.deviceInfo, {}}),
          "refuses a new connection with no endpoint");
    check(!store.save({home.instanceId, "Emptied", home.token, home.deviceInfo, {}}),
          "refuses to clear a connection's endpoints");
    expect(store, {home}, "a refused connection changes nothing");
}

void upgradesTheDatabase() {
    const Disk disk;
    const QVariantList cached{"[\"workspace\"]", "hash", QByteArray("body"), "2026-11-30 11:02:00"};
    {
        const auto db = disk.open(VaultQueries::migrations.mid(0, 2));
        check(db->exec("INSERT INTO query_cache(key, hash, body, fetched_at) VALUES(?, ?, ?, ?)", cached),
              "fills the previous schema");
        check(!ConnectionStore(*db).list(), "a database error is not an empty list");
    }
    const auto db = disk.open();
    const auto rows = db->query("SELECT key, hash, body, fetched_at FROM query_cache");
    check(rows && *rows == QList<QVariantList>{cached}, "upgrading keeps the cached data");
    ConnectionStore store(*db);
    store.save(home);
    expect(store, {home}, "an upgraded database stores connections");
}

} // namespace

int main() {
    survivesReopening();
    choosesTheDefault();
    removes();
    updatesInPlace();
    refusesNoEndpoint();
    upgradesTheDatabase();
    return failures ? 1 : 0;
}

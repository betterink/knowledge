#include "DiscoveredInstances.h"
#include "TestSupport.h"
#include <QtCore/QDebug>

namespace {

const QHostAddress desk("192.168.1.20");
const QHostAddress moved("192.168.1.77");
const QHostAddress bridge("192.168.64.1");
const QByteArray id = QByteArray("ab").repeated(32);

// python-zeroconf 0.154.1 announcing "Jared's v1.2 café" on desk and bridge, port 8080, with compressed names.
const QByteArray announcement = QByteArray::fromHex(
    "0000840000000005000000000a5f6b6e6f776c65646765045f746370056c6f63616c00000c00010000119400150a"
    "4a617265642773207631073220636166c3a9c00c"
    "c02d00218001000000780023000000001f901a6b6e6f776c656467652d61626162616261626162616261626162c01c"
    "c02d001080010000119400484369643d"
    "61626162616261626162616261626162616261626162616261626162616261626162616261626162616261626162616261626162"
    "616261626162616261626162"
    "03763d31c05400018001000000780004c0a80114c05400018001000000780004c0a84001");

// An encoder that shares nothing with the code under test.
QByteArray u16(int value) { return QByteArray::fromHex(QByteArray::number(value, 16).rightJustified(4, '0')); }
QByteArray name(const QList<QByteArray> &labels) {
    QByteArray wire;
    for (const QByteArray &label : labels)
        wire += static_cast<char>(label.size()) + label;
    return wire + '\0';
}
const QByteArray service = name({"_knowledge", "_tcp", "local"});
QByteArray instance(const QByteArray &label) { return name({label, "_knowledge", "_tcp", "local"}); }
QByteArray host(const QByteArray &label) { return name({label, "local"}); }
constexpr int shared = 0x0001, flush = 0x8001;
QByteArray record(const QByteArray &owner, int type, const QByteArray &data, int ttl = 120, int recordClass = flush) {
    return owner + u16(type) + u16(recordClass) + u16(0) + u16(ttl) + u16(static_cast<int>(data.size())) + data;
}
QByteArray ptr(const QByteArray &label, int ttl = 4500) { return record(service, 12, instance(label), ttl, shared); }
QByteArray srv(const QByteArray &label, int port, int ttl = 120) {
    return record(instance(label), 33, u16(0) + u16(0) + u16(port) + host(label), ttl);
}
QByteArray txt(const QByteArray &label, const QList<QByteArray> &strings, int ttl = 4500) {
    return record(instance(label), 16, name(strings).chopped(1), ttl);
}
QByteArray a(const QByteArray &label, const QHostAddress &address, int ttl = 120) {
    const quint32 value = address.toIPv4Address();
    return record(host(label), 1, u16(static_cast<int>(value >> 16)) + u16(static_cast<int>(value & 0xFFFF)), ttl);
}
QByteArray response(const QList<QByteArray> &records, int flags = 0x8400) {
    return u16(0) + u16(flags) + u16(0) + u16(static_cast<int>(records.size())) + u16(0) + u16(0) + records.join();
}
QByteArray core(const QByteArray &label, const QHostAddress &address, int port = 8080) {
    return response({ptr(label), srv(label, port), txt(label, {"id=" + id, "v=1"}), a(label, address)});
}

QVariant role(const DiscoveredInstances &instances, int row, const QByteArray &name) {
    return instances.data(instances.index(row), instances.roleNames().key(name));
}
QList<QHostAddress> addresses(const DiscoveredInstances &instances) {
    const QList<Instance> matches = instances.withId(id);
    return matches.size() == 1 ? matches.first().addresses : QList<QHostAddress>();
}

void listing() {
    DiscoveredInstances instances;
    check(!instances.receive(announcement, desk, 0) && instances.rowCount() == 1, "a complete announcement is listed");
    if (instances.rowCount() != 1) return;
    check(role(instances, 0, "name") == QString::fromUtf8("Jared's v1.2 café"),
          "a name zeroconf split at its dot is whole");
    check(role(instances, 0, "address") == "192.168.1.20" && role(instances, 0, "port") == 8080, "address and port");
    check(role(instances, 0, "instanceId") == QString(id) && role(instances, 0, "version") == "1", "TXT id and v");
    check(addresses(instances) == QList{desk, bridge}, "every address is kept");
    instances.receive(core("v1.2 café", moved), moved, 0);
    check(role(instances, 1, "name") == QString::fromUtf8("v1.2 café"), "a single dotted label is exact");
}

void assembly() {
    DiscoveredInstances instances;
    check(!instances.receive(response({srv("Desk", 8080)}), desk, 0), "an unannounced instance is not learned");
    check(instances.receive(response({ptr("Desk")}), desk, 0), "a learned instance lacking records is reported");
    check(!instances.receive(response({ptr("Desk")}), desk, 1), "it is reported once");
    instances.receive(response({txt("Desk", {"id=" + id})}), desk, 2);
    check(instances.rowCount() == 0, "an instance without an address is not listed");
    instances.receive(response({a("DESK", desk)}), desk, 3);
    check(addresses(instances) == QList{desk}, "separate packets and other letter case complete an instance");

    DiscoveredInstances reversed;
    reversed.receive(
        response({a("Desk", desk), txt("Desk", {"ID=" + id, "id=other", "v"}), srv("Desk", 1), ptr("Desk")}), desk, 0);
    check(addresses(reversed) == QList{desk}, "record order does not matter and the first TXT key wins");

    DiscoveredInstances foreign;
    const QByteArray ipp = name({"_ipp", "_tcp", "local"});
    const QByteArray printer = name({"Desk", "_ipp", "_tcp", "local"});
    foreign.receive(response({record(ipp, 12, printer), record(ipp, 12, instance("Desk")), record(service, 12, printer),
                              record(printer, 33, u16(0) + u16(0) + u16(1) + host("Desk")), a("Desk", desk)}),
                    desk, 0);
    check(!foreign.nextExpiry(), "another service type is ignored");
}

void expiry() {
    DiscoveredInstances instances;
    check(!instances.nextExpiry(), "nothing cached never expires");
    instances.receive(response({ptr("Desk"), srv("Desk", 8080), txt("Desk", {"id=" + id}), a("Desk", desk, 300)}), desk,
                      0);
    check(instances.nextExpiry() == 120000, "the shortest TTL expires first");
    instances.expire(119999);
    check(instances.rowCount() == 1, "an instance is listed until its SRV expires");
    instances.expire(120000);
    check(instances.rowCount() == 0, "an expired SRV removes the instance");

    instances.receive(core("Desk", desk), desk, 200000);
    const QByteArray goodbye = response({ptr("Desk", 0), srv("Desk", 8080, 0), a("Desk", desk, 0)});
    instances.receive(goodbye, desk, 201000);
    check(instances.nextExpiry() == 202000 && instances.rowCount() == 1, "a goodbye waits one second");
    instances.expire(202000);
    check(instances.rowCount() == 0, "a goodbye removes the instance");
    DiscoveredInstances unknown;
    unknown.receive(goodbye, desk, 0);
    check(!unknown.nextExpiry(), "a goodbye for an unknown instance caches nothing");
}

void addressChoice() {
    DiscoveredInstances instances;
    instances.receive(core("Desk", desk), desk, 0);
    instances.receive(core("Desk", moved, 9090), moved, 5000);
    check(addresses(instances) == QList{moved, desk}, "a moved instance offers its new address first");
    check(role(instances, 0, "port") == 9090, "the newest SRV wins");
    instances.expire(6000);
    check(addresses(instances) == QList{moved}, "the cache-flush bit drops the old address after one second");

    DiscoveredInstances bridged;
    const QByteArray both =
        response({ptr("Desk"), srv("Desk", 1), txt("Desk", {"id=" + id}), a("Desk", bridge), a("Desk", desk)});
    bridged.receive(both, desk, 0);
    check(addresses(bridged) == QList{desk, bridge}, "the sending address comes first");

    bridged.receive(response({a("Desk", moved)}), desk, 1000);
    bridged.expire(3000);
    check(addresses(bridged).size() == 3, "a flush spares records under a second old");

    DiscoveredInstances multihomed;
    multihomed.receive(announcement, desk, 0);
    multihomed.receive(announcement, bridge, 1);
    check(addresses(multihomed) == QList{desk, bridge}, "copies from each interface keep the address order");

    DiscoveredInstances claimed;
    claimed.receive(core("Desk", desk), desk, 0);
    claimed.receive(core("Impostor", moved), moved, 0);
    check(claimed.withId(id).size() == 2 && claimed.withId("other").isEmpty(), "every claimant of an ID is returned");
}

void rowChanges() {
    DiscoveredInstances instances;
    QStringList changes;
    const auto log = [&changes](const QString &change) {
        return [&changes, change](const QModelIndex &, int first, int last) {
            changes += QString("%1 %2-%3").arg(change).arg(first).arg(last);
        };
    };
    QObject::connect(&instances, &QAbstractItemModel::rowsInserted, &instances, log("insert"));
    QObject::connect(&instances, &QAbstractItemModel::rowsRemoved, &instances, log("remove"));
    QObject::connect(&instances, &QAbstractItemModel::dataChanged, &instances,
                     [&](const QModelIndex &from, const QModelIndex &to) { log("change")({}, from.row(), to.row()); });
    QObject::connect(&instances, &QAbstractItemModel::modelReset, &instances, [&] { changes += "reset"; });
    instances.receive(core("Desk", desk), desk, 0);
    instances.receive(core("Laptop", bridge), bridge, 0);
    check(changes == QStringList{"insert 0-0", "insert 1-1"}, "each instance inserts one row");
    changes.clear();
    instances.receive(core("Laptop", bridge), bridge, 60000);
    instances.receive(core("Desk", desk), desk, 60001);
    check(changes.isEmpty(), "an unchanged refresh emits nothing");
    instances.receive(core("Laptop", bridge, 9090), bridge, 60500);
    instances.receive(response({ptr("Desk", 0)}), desk, 60500);
    instances.expire(61500);
    check(changes == QStringList{"change 1-1", "remove 0-0"}, "only the affected rows change");
}

void malformed() {
    const auto lists = [](const QByteArray &datagram) {
        DiscoveredInstances instances;
        instances.receive(datagram, desk, 0);
        return instances.nextExpiry().has_value();
    };
    for (qsizetype size = 0; size < announcement.size(); ++size)
        check(!lists(announcement.first(size)), QString("a packet cut to %1 bytes is ignored").arg(size));
    const auto pointing = [](int offset) { return response({ptr("Desk"), record(u16(0xC000 | offset), 1, "abcd")}); };
    const int second = static_cast<int>(response({ptr("Desk")}).size());
    check(lists(pointing(12)), "a backward pointer is followed");
    check(!lists(pointing(second)) && !lists(pointing(second + 2)), "self and forward pointers are rejected");
    const QByteArray longName = name(QList<QByteArray>(5, QByteArray(60, 'x')));
    check(!lists(response({ptr("Desk"), record(longName, 1, "abcd")})), "a name over 255 bytes is rejected");
    check(!lists(response({ptr("Desk"), service + u16(16) + u16(1) + u16(0) + u16(9) + u16(99) + "abcd"})),
          "rdata past the packet is rejected");
    check(!lists(response({ptr("Desk"), record(service, 33, u16(0) + u16(0) + u16(1) + "\x05")})),
          "a name past its rdata is rejected");
    check(!lists(response({ptr("Desk"), record(service, 16, "\x05id")})), "a string past its rdata is rejected");
    check(!lists(response({ptr("Desk")}, 0x0000)) && !lists(response({ptr("Desk")}, 0x8C00))
              && !lists(response({ptr("Desk")}, 0x8403)),
          "queries, other opcodes and errors are ignored");
}

void querying() {
    DiscoveredInstances instances;
    const QByteArray header = QByteArray::fromHex("000000000001000000000000");
    const QByteArray browse = QByteArray::fromHex("0a5f6b6e6f776c65646765045f746370056c6f63616c00000c0001");
    check(buildQuery(instances.questions(0)) == header + browse, "an empty cache asks for the service");
    instances.receive(response({ptr("Desk")}), desk, 0);
    const QByteArray unresolved = u16(0) + u16(0) + u16(3) + QByteArray(6, '\0') + browse + instance("Desk") + u16(33)
                                  + u16(1) + instance("Desk") + u16(16) + u16(1);
    check(buildQuery(instances.questions(0)) == unresolved, "missing records are asked for");
    instances.receive(core("Desk", desk), desk, 0);
    check(instances.questions(60000).size() == 1, "fresh records are not asked for");
    check(instances.questions(60001).size() == 3, "SRV and A are asked for past half their TTL");

    const auto flood = [&instances](int first) {
        for (int i = first; i < first + 1000; ++i)
            instances.receive(response({ptr("Flood " + QByteArray::number(i))}), desk, 0);
        return instances.questions(0).size();
    };
    const qsizetype questions = flood(0);
    check(flood(1000) == questions && buildQuery(instances.questions(0)).size() <= 1472, "a flood stays bounded");
}

} // namespace

int main() {
    listing();
    assembly();
    expiry();
    addressChoice();
    rowChanges();
    malformed();
    querying();
    if (failures) return 1;
    qInfo() << "PASS: zeroconf announcement, split and reordered records, foreign service, TTL and goodbye expiry,"
               " moved address, sender preference, duplicate IDs, minimal row changes, malformed packets, query bytes,"
               " bounded flood";
    return 0;
}

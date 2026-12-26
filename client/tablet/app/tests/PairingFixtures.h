#pragma once
#include "DiscoveredInstances.h"
#include "FakeCore.h"
#include <QtCore/QDataStream>
#include <QtCore/QFile>
#include <QtNetwork/QSslKey>
#include <QtNetwork/QSslServer>

// A Core served over TLS as one of the network tests' identities.
struct SecureCore : FakeCore {
    QString instanceId;
    explicit SecureCore(const QString &identity) : FakeCore(std::make_unique<QSslServer>()) {
        answer = [](const CoreRequest &) { return CoreAnswer{}; };
        present(identity);
    }
    void present(const QString &identity) {
        const auto fixture = [&](const QString &suffix) {
            QFile file(QString(NETWORK_FIXTURES "/%1.test.%2").arg(identity, suffix));
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const QSslCertificate certificate(fixture("crt"));
        QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
        tls.setLocalCertificate(certificate);
        tls.setPrivateKey(QSslKey(fixture("key"), QSsl::Ec));
        static_cast<QSslServer &>(server).setSslConfiguration(tls);
        instanceId = certificate.digest(QCryptographicHash::Sha256).toHex();
    }
    QString address() const { return QString("127.0.0.1:%1").arg(server.serverPort()); }
};

inline QByteArray dnsName(const QByteArrayList &labels) {
    QByteArray wire;
    for (const QByteArray &label : labels)
        wire += static_cast<char>(label.size()) + label;
    return wire + '\0';
}

// Advertises an instance over mDNS, as Core's discovery container does.
inline void advertise(DiscoveredInstances &instances, const QByteArray &name, const QString &instanceId, quint16 port,
                      const QStringList &addresses = {"127.0.0.1"}) {
    const QByteArray service = dnsName({"_knowledge", "_tcp", "local"}), host = dnsName({name, "local"});
    const QByteArray instance = dnsName({name, "_knowledge", "_tcp", "local"});
    QByteArray datagram;
    QDataStream out(&datagram, QIODevice::WriteOnly);
    const auto record = [&out](const QByteArray &owner, quint16 type, const QByteArray &data) {
        out.writeRawData(owner.constData(), static_cast<int>(owner.size()));
        out << type << quint16(1) << quint32(120) << quint16(data.size());
        out.writeRawData(data.constData(), static_cast<int>(data.size()));
    };
    out << quint16(0) << quint16(0x8400) << quint16(0) << quint16(3 + addresses.size()) << quint32(0);
    record(service, 12, instance);
    record(instance, 33, QByteArray(4, '\0') + static_cast<char>(port >> 8) + static_cast<char>(port) + host);
    record(instance, 16, dnsName({"id=" + instanceId.toLatin1()}).chopped(1));
    for (const QString &address : addresses) {
        QByteArray data;
        QDataStream(&data, QIODevice::WriteOnly) << QHostAddress(address).toIPv4Address();
        record(host, 1, data);
    }
    instances.receive(datagram, QHostAddress(addresses.first()), 0);
}

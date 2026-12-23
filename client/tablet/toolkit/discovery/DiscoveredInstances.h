#pragma once
#include "DnsMessage.h"
#include <QtCore/QAbstractListModel>
#include <optional>

struct Instance {
    QString name;
    // Never empty; the likeliest to be reachable comes first.
    QList<QHostAddress> addresses;
    quint16 port;
    QString instanceId;
    QString version;
    friend bool operator==(const Instance &a, const Instance &b) {
        return a.name == b.name && a.addresses == b.addresses && a.port == b.port && a.instanceId == b.instanceId
               && a.version == b.version;
    }
};

// The live Core instances heard over multicast DNS. Times are milliseconds on one caller-owned clock.
class DiscoveredInstances : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { NameRole = Qt::UserRole, AddressRole, PortRole, InstanceIdRole, VersionRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    // True when a newly learned instance still lacks records.
    bool receive(const QByteArray &datagram, const QHostAddress &sender, qint64 nowMs);
    void expire(qint64 nowMs);
    std::optional<qint64> nextExpiry() const;
    QList<DnsQuestion> questions(qint64 nowMs) const;
    // Anyone can advertise an ID: try every match and let HttpClient's pin decide.
    QList<Instance> withId(const QString &instanceId) const;
private:
    struct Cached {
        DnsRecord record;
        qint64 receivedMs;
        qint64 expiresMs;
        bool selfAnnounced; // Sent from the address it names.
    };
    struct Row {
        DnsName name;
        Instance instance;
    };
    bool accepts(const DnsRecord &record) const;
    bool store(const DnsRecord &record, const QHostAddress &sender, qint64 nowMs);
    template <class Data> QList<const Cached *> newestFirst(const DnsName &name) const;
    std::optional<Instance> resolve(const DnsName &name) const;
    void updateRows();
    QList<Cached> m_records;
    QList<Row> m_rows;
};

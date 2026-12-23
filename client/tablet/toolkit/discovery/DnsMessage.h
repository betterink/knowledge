#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtNetwork/QHostAddress>
#include <variant>

// A name in uncompressed wire format; equality ignores ASCII case.
struct DnsName {
    QByteArray wire;
    QByteArray label() const { return wire.mid(1, wire.at(0)); }
    DnsName parent() const { return {wire.mid(1 + wire.at(0))}; }
    friend bool operator==(const DnsName &a, const DnsName &b) {
        return a.wire.compare(b.wire, Qt::CaseInsensitive) == 0;
    }
};

struct DnsPointer {
    DnsName target;
    friend bool operator==(const DnsPointer &a, const DnsPointer &b) { return a.target == b.target; }
};
struct DnsService {
    DnsName target;
    quint16 port;
    friend bool operator==(const DnsService &a, const DnsService &b) {
        return a.target == b.target && a.port == b.port;
    }
};
// Length-prefixed "key=value" strings.
struct DnsText {
    QByteArray strings;
    // The key's first value, ignoring ASCII case.
    QByteArray value(QByteArrayView key) const;
    friend bool operator==(const DnsText &a, const DnsText &b) { return a.strings == b.strings; }
};

struct DnsRecord {
    DnsName name;
    quint32 ttl;
    bool cacheFlush;
    // Each kind is found through the ones before it.
    std::variant<DnsPointer, DnsService, DnsText, QHostAddress> data;
};

enum class DnsType : quint16 { Address = 1, Pointer = 12, Text = 16, Service = 33 };

struct DnsQuestion {
    DnsName name;
    DnsType type;
};

// Empty unless the datagram is a well-formed response.
QList<DnsRecord> parseResponse(const QByteArray &datagram);
// Drops questions that do not fit one Ethernet frame.
QByteArray buildQuery(const QList<DnsQuestion> &questions);

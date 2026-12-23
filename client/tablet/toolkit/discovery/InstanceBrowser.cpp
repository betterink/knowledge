#include "InstanceBrowser.h"
#include <QtCore/QDebug>
#include <QtNetwork/QNetworkDatagram>
#include <algorithm>
#include <limits>

namespace {

const QHostAddress multicastGroup(QStringLiteral("224.0.0.251"));
constexpr quint16 multicastPort = 5353;
constexpr int firstIntervalMs = 1000;
constexpr int longestIntervalMs = 30000;

// Null when the interface cannot carry multicast over IPv4.
QHostAddress multicastAddress(const QNetworkInterface &interface) {
    constexpr auto required = QNetworkInterface::IsUp | QNetworkInterface::IsRunning | QNetworkInterface::CanMulticast;
    if ((interface.flags() & (required | QNetworkInterface::IsLoopBack)) != required) return {};
    for (const QNetworkAddressEntry &entry : interface.addressEntries())
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) return entry.ip();
    return {};
}

} // namespace

InstanceBrowser::InstanceBrowser(QObject *parent) : QObject(parent), m_queryIntervalMs(firstIntervalMs) {
    m_clock.start();
    m_queryTimer.setSingleShot(true);
    m_expiryTimer.setSingleShot(true);
    connect(&m_socket, &QUdpSocket::readyRead, this, &InstanceBrowser::receive);
    connect(&m_queryTimer, &QTimer::timeout, this, &InstanceBrowser::query);
    connect(&m_expiryTimer, &QTimer::timeout, this, [this] {
        m_instances.expire(m_clock.elapsed());
        scheduleExpiry();
    });
    m_queryTimer.start(0);
}

void InstanceBrowser::query() {
    QList<QNetworkInterface> interfaces;
    QList<std::pair<int, QHostAddress>> links;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        const QHostAddress address = multicastAddress(interface);
        if (address.isNull()) continue;
        interfaces.append(interface);
        links.append({interface.index(), address});
    }
    if (links != m_links) m_queryIntervalMs = firstIntervalMs;
    if (links != m_links || m_joined.size() != links.size()) join(interfaces);
    m_links = links;
    const QByteArray message = buildQuery(m_instances.questions(m_clock.elapsed()));
    for (const QNetworkInterface &interface : std::as_const(m_joined)) {
        m_socket.setMulticastInterface(interface);
        m_socket.writeDatagram(message, multicastGroup, multicastPort);
    }
    m_queryTimer.start(m_queryIntervalMs);
    m_queryIntervalMs = std::min(2 * m_queryIntervalMs, longestIntervalMs);
}

// Rebinding drops memberships of interfaces that went away.
void InstanceBrowser::join(const QList<QNetworkInterface> &interfaces) {
    m_joined.clear();
    m_socket.abort();
    if (!m_socket.bind(QHostAddress::AnyIPv4, multicastPort, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        qWarning() << "Core discovery cannot bind UDP port" << multicastPort << m_socket.errorString();
        return;
    }
    m_socket.setSocketOption(QAbstractSocket::MulticastTtlOption, 255);
    for (const QNetworkInterface &interface : interfaces)
        if (m_socket.joinMulticastGroup(multicastGroup, interface)) m_joined.append(interface);
}

void InstanceBrowser::receive() {
    while (m_socket.hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_socket.receiveDatagram();
        if (datagram.senderPort() != multicastPort) continue;
        if (!m_instances.receive(datagram.data(), datagram.senderAddress(), m_clock.elapsed())) continue;
        m_queryIntervalMs = firstIntervalMs;
        if (m_queryTimer.remainingTime() > firstIntervalMs) m_queryTimer.start(firstIntervalMs);
    }
    scheduleExpiry();
}

void InstanceBrowser::scheduleExpiry() {
    const std::optional<qint64> next = m_instances.nextExpiry();
    if (!next) return;
    const qint64 wait = *next - m_clock.elapsed();
    m_expiryTimer.start(static_cast<int>(std::clamp<qint64>(wait, 0, std::numeric_limits<int>::max())));
}

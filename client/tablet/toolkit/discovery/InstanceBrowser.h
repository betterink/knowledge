#pragma once
#include "DiscoveredInstances.h"
#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkInterface>
#include <QtNetwork/QUdpSocket>
#include <utility>

// Keeps instances() current from construction to destruction.
class InstanceBrowser : public QObject {
    Q_OBJECT
public:
    explicit InstanceBrowser(QObject *parent = nullptr);
    DiscoveredInstances *instances() { return &m_instances; }
private:
    void query();
    void join(const QList<QNetworkInterface> &interfaces);
    void receive();
    void scheduleExpiry();
    DiscoveredInstances m_instances;
    QUdpSocket m_socket;
    QElapsedTimer m_clock;
    QTimer m_queryTimer;
    QTimer m_expiryTimer;
    int m_queryIntervalMs;
    // The index and IPv4 address of each usable interface.
    QList<std::pair<int, QHostAddress>> m_links;
    QList<QNetworkInterface> m_joined;
};

#pragma once
#include "ApiModels.h"
#include "ConnectionStore.h"
#include "HttpClient.h"
#include <QtCore/QModelIndex>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtQml/qqmlregistration.h>
#include <list>
#include <memory>
#include <optional>

// Pairs this device with a chosen Core instance and saves the connection.
class PairingStore : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    Q_PROPERTY(Stage stage READ stage NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The approval request ran out; a code already issued still works.
    Q_PROPERTY(bool expired READ expired NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString address READ address NOTIFY changed)
    // The part of the certificate fingerprint that Core displays.
    Q_PROPERTY(QString fingerprint READ fingerprint NOTIFY changed)
public:
    enum class Stage { Choosing, Method, Awaiting, Confirming, Entering };
    Q_ENUM(Stage)
    explicit PairingStore(ConnectionStore &connections, int timeoutMs = 10000, QObject *parent = nullptr);
    Stage stage() const { return m_stage; }
    bool busy() const { return m_attempt != nullptr; }
    QString error() const { return m_error; }
    bool expired() const { return m_stage == Stage::Awaiting && !m_expiry.isActive(); }
    QString name() const { return m_name; }
    QString address() const { return QUrl(m_endpoints.value(0)).authority(); }
    QString fingerprint() const { return m_instanceId.left(16); }
    // Connects to a row of DiscoveredInstances.
    Q_INVOKABLE void choose(const QModelIndex &row);
    // Connects to an IPv4 address or host name with an optional port.
    Q_INVOKABLE void chooseAddress(const QString &typed);
    // Asks an administrator for a code; again once the last request expired.
    Q_INVOKABLE void requestApproval();
    // Goes on to the fingerprint with a code, requested or not.
    Q_INVOKABLE void proceed();
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void reject();
    // Only sends a code once its fingerprint is confirmed.
    Q_INVOKABLE void redeem(const QString &code);
    // Returns one stage and cancels anything but a sent code.
    Q_INVOKABLE void back();
signals:
    void changed();
    void paired();
private:
    using Done = std::function<void(const HttpResponse &)>;
    bool ready(Stage stage) const { return m_stage == stage && !busy(); }
    void enter(Stage stage, const QString &error = {});
    void connectTo(const QString &name, const QStringList &endpoints, const std::optional<QString> &advertisedId);
    void probe(qsizetype index, const std::optional<QString> &advertisedId, const QStringList &failures);
    void post(const QString &path, const QByteArray &body, Done done);
    void settle();
    void save(const api::PairResponse &pairing);
    QString failure(const HttpResponse &response) const;
    ConnectionStore &m_connections;
    const int m_timeoutMs;
    const api::PairingDevice m_device;
    Stage m_stage = Stage::Choosing;
    QString m_error;
    QString m_name;
    QStringList m_endpoints; // The reached one first.
    QString m_instanceId;
    std::optional<QString> m_requestId;
    QTimer m_expiry;
    // One per probe; the last is pinned. A callback must not destroy its own.
    std::list<HttpClient> m_clients;
    std::unique_ptr<QObject> m_attempt; // Destroying it cancels the request.
};

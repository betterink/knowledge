#include "PairingStore.h"
#include "DiscoveredInstances.h"
#include <QtCore/QDateTime>
#include <QtCore/QSysInfo>
#include <algorithm>
#include <limits>

namespace {

// Core refuses blank fields.
api::PairingDevice thisDevice() {
    const QString name = QSysInfo::machineHostName();
    return {name.isEmpty() ? QString("reMarkable") : name, QSysInfo::prettyProductName()};
}

QUrl endpoint(const QString &host, int port) {
    QUrl url;
    url.setScheme("https");
    url.setHost(host, QUrl::StrictMode);
    url.setPort(port);
    return url;
}

} // namespace

PairingStore::PairingStore(ConnectionStore &connections, int timeoutMs, QObject *parent)
    : QObject(parent), m_connections(connections), m_timeoutMs(timeoutMs), m_device(thisDevice()) {
    m_expiry.setSingleShot(true);
    connect(&m_expiry, &QTimer::timeout, this, &PairingStore::changed);
}

void PairingStore::choose(const QModelIndex &row) {
    const auto *instances = qobject_cast<const DiscoveredInstances *>(row.model());
    const QString id = row.data(DiscoveredInstances::InstanceIdRole).toString();
    QStringList endpoints;
    for (const Instance &instance : instances->withId(id))
        for (const QHostAddress &address : instance.addresses)
            endpoints << endpoint(address.toString(), instance.port).toString();
    endpoints.removeDuplicates();
    connectTo(row.data(DiscoveredInstances::NameRole).toString(), endpoints, id);
}

void PairingStore::chooseAddress(const QString &typed) {
    const QStringList parts = typed.trimmed().toLower().split(':');
    const int port = parts.size() == 1 ? 8080 : parts[1].toUShort();
    const QUrl url = endpoint(parts[0], port);
    // QUrl drops a malformed host and expands shorthand such as 10.1.
    if (parts.size() <= 2 && port && !parts[0].isEmpty() && url.host() == parts[0])
        return connectTo(url.host(), {url.toString()}, std::nullopt);
    if (ready(Stage::Choosing)) enter(Stage::Choosing, "Enter an address such as 192.168.1.20 or core.local:8080.");
}

void PairingStore::requestApproval() {
    if (!ready(Stage::Method) && !ready(Stage::Awaiting)) return;
    post("pair/request", api::encode(api::CreatePairingRequest{m_device}), [this](const HttpResponse &response) {
        const auto receipt = response.ok() ? api::parse<api::PairingReceipt>(response.body) : std::nullopt;
        if (response.status == 429) return enter(m_stage, "Too many requests. Wait a minute and try again.");
        if (!receipt) return enter(m_stage, failure(response));
        m_requestId = receipt->request_id;
        m_expiry.start(static_cast<int>(std::clamp<qint64>(receipt->expires_at - QDateTime::currentMSecsSinceEpoch(), 0,
                                                           std::numeric_limits<int>::max())));
        enter(Stage::Awaiting);
    });
}

void PairingStore::proceed() {
    if (ready(Stage::Method) || ready(Stage::Awaiting)) enter(Stage::Confirming);
}

void PairingStore::confirm() {
    if (ready(Stage::Confirming)) enter(Stage::Entering);
}

void PairingStore::reject() {
    if (ready(Stage::Confirming)) enter(Stage::Choosing, "The fingerprints did not match, so no code was sent.");
}

void PairingStore::redeem(const QString &code) {
    if (!ready(Stage::Entering)) return;
    post("pair", api::encode(api::RedeemPairingCode{code, m_device, m_requestId}),
         [this](const HttpResponse &response) {
             const auto pairing = response.ok() ? api::parse<api::PairResponse>(response.body) : std::nullopt;
             if (pairing) return save(*pairing);
             if (response.status == 401) return enter(Stage::Entering, "That code is wrong or has expired.");
             if (response.status == 429)
                 return enter(Stage::Method, "Too many wrong codes. Request approval again or run pair again.");
             enter(Stage::Entering, failure(response));
         });
}

void PairingStore::back() {
    // Core may already have registered this device.
    if (m_stage == Stage::Entering && busy()) return;
    m_attempt.reset();
    switch (m_stage) {
    case Stage::Choosing:
    case Stage::Method: return enter(Stage::Choosing);
    case Stage::Awaiting: return enter(Stage::Method);
    case Stage::Confirming: return enter(m_requestId ? Stage::Awaiting : Stage::Method);
    case Stage::Entering: return enter(Stage::Confirming);
    }
}

void PairingStore::enter(Stage stage, const QString &error) {
    // Choosing a method forgets the last request.
    if (stage == Stage::Method) m_requestId.reset();
    m_stage = stage;
    m_error = error;
    emit changed();
}

void PairingStore::connectTo(const QString &name, const QStringList &endpoints,
                             const std::optional<QString> &advertisedId) {
    if (!ready(Stage::Choosing)) return;
    m_name = name;
    m_endpoints = endpoints;
    m_clients.clear();
    m_attempt = std::make_unique<QObject>();
    enter(Stage::Choosing);
    probe(0, advertisedId, {});
}

// Takes the first endpoint with the advertised certificate, or a typed address's own.
void PairingStore::probe(qsizetype index, const std::optional<QString> &advertisedId, const QStringList &failures) {
    if (index == m_endpoints.size()) {
        settle();
        return enter(Stage::Choosing, QString("Couldn't connect to %1.\n%2").arg(m_name, failures.join('\n')));
    }
    const QUrl url(m_endpoints[index]);
    m_clients.emplace_back(url, m_timeoutMs);
    m_clients.back().probe(m_attempt.get(), [this, url, index, advertisedId, failures](const IdentityProbe &found) {
        if (!found.error.isEmpty() || found.instanceId != advertisedId.value_or(found.instanceId)) {
            const QString reason = found.error.isEmpty() ? QString("not the advertised instance") : found.error;
            return probe(index + 1, advertisedId, failures + QStringList(url.authority() + ": " + reason));
        }
        settle();
        m_instanceId = found.instanceId;
        m_endpoints.move(index, 0);
        m_clients.emplace_back(url, m_timeoutMs, m_instanceId);
        enter(Stage::Method);
    });
}

void PairingStore::post(const QString &path, const QByteArray &body, Done done) {
    m_attempt = std::make_unique<QObject>();
    m_clients.back().postJson(path, body, m_attempt.get(),
                              [this, done = std::move(done)](const HttpResponse &response) {
                                  settle();
                                  done(response);
                              });
    enter(m_stage);
}

// Ends an attempt from inside its own callback.
void PairingStore::settle() { m_attempt.release()->deleteLater(); }

void PairingStore::save(const api::PairResponse &pairing) {
    if (m_connections.save({m_instanceId, m_name, pairing.token.toUtf8(), m_device.info, m_endpoints}))
        return emit paired();
    enter(Stage::Method, "Couldn't save the connection on this device. Pair again with a new code.");
}

QString PairingStore::failure(const HttpResponse &response) const {
    return QString("The request to %1 failed: %2")
        .arg(address(), response.error.isEmpty() ? QString("HTTP %1").arg(response.status) : response.error);
}

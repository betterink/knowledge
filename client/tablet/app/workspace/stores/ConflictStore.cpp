#include "ConflictStore.h"
#include <QtCore/QDebug>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUuid>

static constexpr int maxRetries = 3;

namespace {

QString pathOf(const QString &id) {
    return "v1/conversions/conflicts/" + QString::fromLatin1(QUrl::toPercentEncoding(id));
}

QVariant toConflict(const QByteArray &body, QString *error) {
    const auto conflict = api::parse<api::MergeConflict>(body, error);
    if (!conflict) return {};
    return QVariantMap{{"id", conflict->id},
                       {"path", conflict->notePath},
                       {"hash", conflict->currentHash},
                       {"base", conflict->baseExcerpt},
                       {"current", conflict->currentExcerpt},
                       {"proposed", conflict->proposedExcerpt}};
}

} // namespace

ConflictStore::ConflictStore(HttpClient *http, QueryClient &client, int retryDelayMs, QObject *parent)
    : QObject(parent), m_http(http), m_client(client), m_retryDelayMs(retryDelayMs) {
    client.define("conflict", {[](const QStringList &key) { return pathOf(key.value(1)); }, toConflict});
}

void ConflictStore::resolve(const QVariantMap &conflict, Choice choice, const QString &replacement) {
    const QString id = conflict["id"].toString(), hash = conflict["hash"].toString();
    if (m_sending.contains(id)) return;
    const auto wireChoice = choice == Choice::KeepCurrent ? api::ResolutionChoice::keep_current
                            : choice == Choice::ApplyMine ? api::ResolutionChoice::apply_mine
                                                          : api::ResolutionChoice::edit;
    const auto edited = choice == Choice::Edit ? std::optional(replacement) : std::nullopt;
    const auto last = m_decisions.constFind(id);
    const bool repeated = last != m_decisions.constEnd() && last->reviewedHash == hash && last->choice == wireChoice
                          && last->editedReplacement == edited;
    if (!repeated) m_decisions[id] = {QUuid::createUuid().toString(QUuid::WithoutBraces), hash, wireChoice, edited};
    m_sending << id;
    emit sendingChanged();
    send(id, conflict["path"].toString(), 0);
}

void ConflictStore::send(const QString &id, const QString &path, int failures) {
    if (!m_http) return settle(id, path, {0, {}, {}, "No server is configured"});
    m_http->postJson(pathOf(id) + "/resolve", api::encode(m_decisions[id]), this,
                     [this, id, path, failures](const HttpResponse &response) {
                         if (response.error.isEmpty() || failures == maxRetries) return settle(id, path, response);
                         QTimer::singleShot(m_retryDelayMs << failures, this,
                                            [this, id, path, failures] { send(id, path, failures + 1); });
                     });
}

void ConflictStore::settle(const QString &id, const QString &path, const HttpResponse &response) {
    QString error = response.error.isEmpty() ? QString("HTTP %1").arg(response.status) : response.error;
    const bool applied = response.ok() && api::parse<api::ApplicationReceipt>(response.body, &error);
    const bool refused = response.error.isEmpty() && (response.status == 409 || response.status == 412);
    // A listener may decide again as soon as this one stops sending.
    if (applied || refused) m_decisions.remove(id);
    m_sending.removeOne(id);
    emit sendingChanged();
    if (applied) {
        m_client.invalidate({"changes", path});
        m_client.invalidate({"conflict", id});
        emit resolved(id);
        return;
    }
    if (response.error.isEmpty() && response.status == 412) {
        const QVariant conflict = toConflict(response.body, &error);
        m_client.invalidate({"conflict", id});
        if (conflict.isValid()) return emit changed(id, conflict.toMap());
    }
    qWarning().noquote() << "Conflict" << id << "decision failed:" << error;
    emit failed(id, error);
}

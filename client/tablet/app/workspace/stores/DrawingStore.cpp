#include "DrawingStore.h"
#include "VaultQueries.h"
#include <QtCore/QDebug>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonValue>
#include <QtCore/QTimer>
#include <QtCore/QUuid>

static constexpr int maxRetries = 3;

namespace {

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QString errorOf(const HttpResponse &response) {
    if (!response.error.isEmpty()) return response.error;
    const QString message = QJsonDocument::fromJson(response.body)["message"].toString();
    return message.isEmpty() ? QString("HTTP %1").arg(response.status) : message;
}

} // namespace

DrawingStore::DrawingStore(HttpClient *http, QueryClient &client, Database &db, int retryDelayMs, QObject *parent)
    : QObject(parent), m_http(http), m_client(client), m_db(db), m_retryDelayMs(retryDelayMs) {
    const auto rows = m_db.query("SELECT path, base, request, newer FROM drawing");
    if (!rows) qCritical().noquote() << "Unsaved drawings unreadable:" << m_db.lastError();
    for (const QVariantList &row : rows.value_or(QList<QVariantList>())) {
        QString error;
        const auto request = api::parse<api::DrawingSave>(row[2].toByteArray(), &error);
        const auto newer = row[3].isNull() ? std::nullopt : std::optional(row[3].toString());
        if (request) m_saves[row[0].toString()] = Draft{row[1].toString(), *request, newer, Failed{"Not saved yet"}};
        else qCritical().noquote() << "Unsaved drawing" << row[0].toString() << "left as it is:" << error;
    }
}

QVariantMap DrawingStore::saves() const {
    QVariantMap saves;
    for (const auto &[path, save] : m_saves)
        saves.insert(path, std::visit([](const auto &each) { return describe(each); }, save));
    return saves;
}

QVariantMap DrawingStore::describe(const Draft &draft) {
    QVariantMap map{{"state", int(State::Saving)}, {"hash", draft.base}, {"scene", draft.scene()}};
    if (const auto *stale = std::get_if<Stale>(&draft.state)) {
        map["state"] = int(State::Stale);
        map["theirs"] = QVariantMap{{"hash", stale->theirs.hash}, {"scene", stale->theirs.scene}};
    } else if (const auto *refused = std::get_if<Refused>(&draft.state)) {
        map["state"] = int(State::Refused);
        map["error"] = refused->error;
    } else if (const auto *failed = std::get_if<Failed>(&draft.state)) {
        map["state"] = int(State::Failed);
        map["error"] = failed->error;
    }
    return map;
}

QVariantMap DrawingStore::describe(const Saved &saved) {
    QVariantMap map{{"state", int(State::Saved)}, {"hash", saved.drawing.hash}};
    if (saved.fetching) map["scene"] = saved.drawing.scene;
    return map;
}

DrawingStore::Draft *DrawingStore::draft(const QString &path) {
    const auto save = m_saves.find(path);
    return save != m_saves.end() ? std::get_if<Draft>(&save->second) : nullptr;
}

void DrawingStore::keep(const QString &path, Draft draft) {
    if (!m_db.exec("REPLACE INTO drawing(path, base, request, newer) VALUES(?, ?, ?, ?)",
                   {path, draft.base, api::encode(draft.request), draft.newer ? QVariant(*draft.newer) : QVariant()}))
        qCritical().noquote() << "Unsaved drawing" << path << "not kept:" << m_db.lastError();
    m_saves[path] = std::move(draft);
}

void DrawingStore::forget(const QString &path) {
    if (!m_db.exec("DELETE FROM drawing WHERE path = ?", {path}))
        qCritical().noquote() << "Unsaved drawing" << path << "not forgotten:" << m_db.lastError();
}

void DrawingStore::save(const QString &path, const QString &baseHash, const QString &scene) {
    const Draft *held = draft(path);
    const bool sending = held && std::holds_alternative<Sending>(held->state);
    const bool unanswered = sending || (held && std::holds_alternative<Failed>(held->state));
    // Core may have saved an unanswered request, so later scenes wait.
    const bool follows = unanswered && held->base == baseHash;
    Draft next = follows ? *held : Draft{baseHash, {newId(), baseHash, scene}, {}, Sending{}};
    next.newer = scene == next.request.scene ? std::nullopt : std::optional(scene);
    const bool underway = follows && sending;
    if (!underway) next.state = Sending{};
    keep(path, std::move(next));
    if (!underway) send(path);
    emit savesChanged();
}

void DrawingStore::discard(const QString &path) {
    if (!draft(path)) return;
    forget(path);
    m_saves.erase(path);
    emit savesChanged();
}

void DrawingStore::resume() {
    for (auto &[path, save] : m_saves) {
        auto *held = std::get_if<Draft>(&save);
        if (!held) continue;
        if (auto *sending = std::get_if<Sending>(&held->state)) sending->failures = 0;
        if (!std::holds_alternative<Failed>(held->state)) continue;
        held->state = Sending{};
        send(path);
    }
    emit savesChanged();
}

void DrawingStore::send(const QString &path) {
    const Draft &held = *draft(path);
    const auto &sending = std::get<Sending>(held.state);
    const auto awaited = [this, path, id = held.request.requestId] {
        const Draft *held = draft(path);
        return held && held->request.requestId == id;
    };
    // None at first, then doubling.
    const int delayMs = (1 << (sending.failures + sending.conflicts)) / 2 * m_retryDelayMs;
    QTimer::singleShot(delayMs, this, [this, path, awaited] {
        if (!awaited()) return;
        const auto done = [this, path, awaited](const HttpResponse &response) {
            if (awaited()) receive(path, response);
        };
        if (!m_http) return done({0, {}, {}, "No server is configured"});
        m_http->postJson(VaultQueries::drawingUrl(path), api::encode(draft(path)->request), this, done);
    });
}

void DrawingStore::receive(const QString &path, const HttpResponse &response) {
    QString error = errorOf(response);
    const bool stale = response.error.isEmpty() && response.status == 412;
    const auto live = response.ok() || stale ? api::parse<api::DrawingScene>(response.body, &error) : std::nullopt;
    if (!live) qWarning().noquote() << "Drawing" << path << "not saved:" << error;
    if (live && !stale && !draft(path)->newer) accept(path, *live);
    else proceed(path, response, live, error);
    emit savesChanged();
    if (live) m_client.setVersion({"drawing", path}, live->hash);
}

void DrawingStore::proceed(const QString &path, const HttpResponse &response,
                           const std::optional<api::DrawingScene> &live, const QString &error) {
    const bool answered = response.error.isEmpty();
    // Another program was writing; any other conflict is final.
    const bool busy = answered && response.status == 409 && error.contains("send it again");
    const bool refused = answered && response.status / 100 == 4 && !busy;
    Draft next = *draft(path);
    auto &sending = std::get<Sending>(next.state);
    if (live && response.ok()) {
        next = {next.base, {newId(), live->hash, next.scene()}, {}, Sending{}};
    } else if (live) {
        next = {next.base, {newId(), next.base, next.scene()}, {}, Stale{*live}};
    } else if (refused && next.newer) {
        next = {next.base, {newId(), next.request.baseHash, next.scene()}, {}, Sending{}};
    } else if (refused) {
        next.state = Refused{error};
    } else if (!answered && sending.failures < maxRetries) {
        ++sending.failures;
    } else if (busy && sending.conflicts < 2) {
        if (++sending.conflicts == 2) next.request.requestId = newId();
    } else {
        next.state = Failed{error};
    }
    const bool sends = std::holds_alternative<Sending>(next.state);
    keep(path, std::move(next));
    if (sends) send(path);
}

void DrawingStore::accept(const QString &path, const api::DrawingScene &live) {
    forget(path);
    auto query = std::make_unique<Query>(&m_client, QStringList{"drawing", path});
    const auto fetched = [this, path] { release(path); };
    connect(query.get(), &Query::stateChanged, this, fetched, Qt::QueuedConnection);
    QMetaObject::invokeMethod(this, fetched, Qt::QueuedConnection);
    m_saves[path] = Saved{live, std::move(query)};
}

// The query now has the save or a later version.
void DrawingStore::release(const QString &path) {
    const auto save = m_saves.find(path);
    auto *saved = save != m_saves.end() ? std::get_if<Saved>(&save->second) : nullptr;
    const Query *query = saved ? saved->fetching.get() : nullptr;
    if (!query || query->fetchStatus() != Query::FetchStatus::Idle || query->status() != Query::Status::Success) return;
    saved->fetching.reset();
    emit savesChanged();
}

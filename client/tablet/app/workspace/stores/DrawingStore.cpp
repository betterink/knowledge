#include "DrawingStore.h"
#include "VaultQueries.h"
#include <QtCore/QDebug>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonValue>
#include <QtCore/QUuid>

namespace {

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QString errorOf(const HttpResponse &response) {
    if (!response.error.isEmpty()) return response.error;
    const QString message = QJsonDocument::fromJson(response.body)["message"].toString();
    return message.isEmpty() ? QString("HTTP %1").arg(response.status) : message;
}

} // namespace

DrawingStore::DrawingStore(HttpClient *http, QueryClient &client, QObject *parent)
    : QObject(parent), m_http(http), m_client(client) {}

QVariantMap DrawingStore::saves() const {
    QVariantMap saves;
    for (const auto &[path, save] : m_saves)
        saves.insert(path, std::visit([](const auto &each) { return describe(each); }, save));
    return saves;
}

QVariantMap DrawingStore::describe(const Draft &draft) {
    QVariantMap map{{"state", int(State::Saving)}, {"hash", draft.request.baseHash}, {"scene", draft.request.scene}};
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

void DrawingStore::save(const QString &path, const QString &baseHash, const QString &scene) {
    const Draft *held = draft(path);
    const bool repeats = held && std::holds_alternative<Failed>(held->state) && held->request.baseHash == baseHash
                         && held->request.scene == scene;
    m_saves[path] = Draft{repeats ? held->request : api::DrawingSave{newId(), baseHash, scene}, Sending{}};
    send(path);
    emit savesChanged();
}

void DrawingStore::discard(const QString &path) {
    if (!draft(path)) return;
    m_saves.erase(path);
    emit savesChanged();
}

void DrawingStore::send(const QString &path) {
    const api::DrawingSave &request = draft(path)->request;
    if (!m_http) return receive(path, {0, {}, {}, "No server is configured"});
    m_http->postJson(VaultQueries::drawingUrl(path), api::encode(request), this,
                     [this, path, id = request.requestId](const HttpResponse &response) {
                         const Draft *held = draft(path);
                         if (held && held->request.requestId == id) receive(path, response);
                     });
}

void DrawingStore::receive(const QString &path, const HttpResponse &response) {
    QString error = errorOf(response);
    const bool answered = response.error.isEmpty();
    const bool stale = answered && response.status == 412;
    const auto live = response.ok() || stale ? api::parse<api::DrawingScene>(response.body, &error) : std::nullopt;
    if (!live) qWarning().noquote() << "Drawing" << path << "not saved:" << error;

    Draft &held = *draft(path);
    if (live && !stale) accept(path, *live);
    else if (live) held.state = Stale{*live};
    else if (answered && response.status / 100 == 4) held.state = Refused{error};
    else held.state = Failed{error};
    emit savesChanged();
    if (live) m_client.setVersion({"drawing", path}, live->hash);
}

void DrawingStore::accept(const QString &path, const api::DrawingScene &live) {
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

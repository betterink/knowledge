#include "DrawingStore.h"
#include "SaveError.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QDebug>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <algorithm>

static constexpr int maxRetries = 3;

namespace {

QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QVariantMap describe(const api::DrawingScene &drawing) {
    return {{"hash", drawing.hash}, {"scene", drawing.scene}, {"images", VaultQueries::toVariantMap(drawing.images)}};
}

} // namespace

DrawingStore::DrawingStore(HttpClient *http, QueryClient &client, Database &db, const WorkspaceStore &workspace,
                           int retryDelayMs, QObject *parent)
    : QObject(parent), m_http(http), m_client(client), m_db(db), m_retryDelayMs(retryDelayMs) {
    follow(workspace);
    connect(&workspace, &WorkspaceStore::listed, this, [this, &workspace] { follow(workspace); });
    const auto rows = m_db.query("SELECT file_id, request, newer, path FROM drawing");
    if (!rows) qCritical().noquote() << "Unsaved drawings unreadable:" << m_db.lastError();
    for (const QVariantList &row : rows.value_or(QList<QVariantList>())) {
        const QString fileId = row[0].toString(), path = row[3].toString();
        if (!path.isEmpty() && !m_paths.contains(fileId)) {
            m_paths[fileId] = path;
            if (!m_ids.contains(path)) m_ids[path] = fileId;
        }
        if (m_paths.value(fileId) != path) keepPath(fileId);
        QString error;
        const auto request = api::parse<api::DrawingSave>(row[1].toByteArray(), &error);
        const auto newer = row[2].isNull() ? std::nullopt : std::optional(row[2].toString());
        if (request) m_saves.insert_or_assign(fileId, Draft{*request, newer, Failed{"Not saved yet"}});
        else qCritical().noquote() << "Unsaved drawing of file" << fileId << "left as it is:" << error;
    }
}

QVariantMap DrawingStore::saves() const {
    QVariantMap saves;
    for (const auto &[fileId, save] : m_saves)
        if (const QString path = pathOf(fileId); !path.isEmpty())
            saves.insert(path, std::visit([](const auto &each) { return describe(each); }, save));
    return saves;
}

QVariantList DrawingStore::deleted() const {
    QVariantList deleted, failed;
    for (const auto &[fileId, save] : m_saves) {
        const auto *held = std::get_if<Draft>(&save);
        const QString path = m_paths.value(fileId);
        if (!held || path.isEmpty() || !m_listed || m_listed->contains(fileId)) continue;
        const bool restores = !held->request.baseHash && !taken(path, fileId);
        if (restores && std::holds_alternative<Sending>(held->state)) continue;
        const bool stale = std::holds_alternative<Stale>(held->state);
        const QString error = !restores ? QString()
                              : stale   ? "Another file was made there."
                                        : describe(*held)["error"].toString();
        (restores ? failed : deleted) << QVariantMap{{"id", fileId}, {"path", path}, {"error", error}};
    }
    return deleted + failed;
}

bool DrawingStore::claimed(const QString &path, const QString &fileId) const {
    return std::any_of(m_saves.begin(), m_saves.end(), [&](const auto &each) {
        const auto *held = std::get_if<Draft>(&each.second);
        return each.first != fileId && m_paths.value(each.first) == path && (!held || !held->request.baseHash);
    });
}

bool DrawingStore::taken(const QString &path, const QString &fileId) const {
    const QString owner = m_ids.value(path);
    return claimed(path, fileId) || (owner != fileId && m_listed && m_listed->contains(owner));
}

QString DrawingStore::pathOf(const QString &fileId) const {
    const QString path = m_paths.value(fileId);
    return m_ids.value(path) == fileId ? path : QString();
}

QString DrawingStore::currentPath(const QString &path) const { return m_paths.value(m_ids.value(path), path); }

void DrawingStore::follow(const WorkspaceStore &workspace) {
    QHash<QString, QString> before, moves;
    for (const QString &fileId : m_paths.keys())
        before[fileId] = pathOf(fileId);
    const QHash<QString, QString> paths = workspace.filePaths();
    if (workspace.syncedAt().isValid()) m_listed = QSet<QString>(paths.keyBegin(), paths.keyEnd());
    for (const auto &[fileId, path] : paths.asKeyValueRange()) {
        m_ids[path] = fileId;
        m_paths[fileId] = path;
        if (const QString last = before.value(fileId); !last.isEmpty() && last != path) moves[last] = path;
    }
    // A file made again at its path takes the unsaved scene.
    for (const auto &[fileId, last] : m_paths.asKeyValueRange()) {
        const QString next = m_ids.value(last);
        const Draft *held = draft(fileId);
        if (!held || before.contains(next) || m_saves.count(next) || claimed(last, fileId)) continue;
        keep(next, {held->request, held->newer, Failed{"Not saved yet"}});
        forget(fileId);
        m_saves.erase(fileId);
    }
    for (auto &[fileId, save] : m_saves) {
        const QString path = pathOf(fileId);
        if (path.isEmpty() || path == before[fileId]) continue;
        if (auto *saved = std::get_if<Saved>(&save); saved && saved->fetching)
            saved->fetching->setKey({"drawing", path});
        auto *held = std::get_if<Draft>(&save);
        if (held) keepPath(fileId);
        if (!held || std::holds_alternative<Sending>(held->state) || std::holds_alternative<Stale>(held->state))
            continue;
        held->state = Sending{};
        send(fileId);
    }
    if (!moves.isEmpty()) emit moved(moves);
    emit savesChanged();
}

QVariantMap DrawingStore::describe(const Draft &draft) {
    QVariantMap map{{"state", int(State::Saving)},
                    {"hash", draft.request.baseHash.value_or(QString())},
                    {"scene", draft.scene()},
                    {"images", VaultQueries::toVariantMap(draft.request.images)}};
    if (const auto *stale = std::get_if<Stale>(&draft.state)) {
        map["state"] = int(State::Stale);
        map["theirs"] = ::describe(stale->theirs);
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
    QVariantMap map{{"hash", saved.drawing.hash}};
    if (saved.fetching) map = ::describe(saved.drawing);
    map["state"] = int(State::Saved);
    return map;
}

DrawingStore::Draft *DrawingStore::draft(const QString &fileId) {
    const auto save = m_saves.find(fileId);
    return save != m_saves.end() ? std::get_if<Draft>(&save->second) : nullptr;
}

void DrawingStore::keep(const QString &fileId, Draft draft) {
    if (!m_db.exec("REPLACE INTO drawing(file_id, request, newer, path) VALUES(?, ?, ?, ?)",
                   {fileId, api::encode(draft.request), draft.newer ? QVariant(*draft.newer) : QVariant(),
                    m_paths.value(fileId)}))
        qCritical().noquote() << "Unsaved drawing of file" << fileId << "not kept:" << m_db.lastError();
    m_saves.insert_or_assign(fileId, std::move(draft));
}

void DrawingStore::keepPath(const QString &fileId) {
    if (!m_db.exec("UPDATE drawing SET path = ? WHERE file_id = ?", {m_paths.value(fileId), fileId}))
        qCritical().noquote() << "Path of unsaved drawing" << fileId << "not kept:" << m_db.lastError();
}

void DrawingStore::forget(const QString &fileId) {
    if (!m_db.exec("DELETE FROM drawing WHERE file_id = ?", {fileId}))
        qCritical().noquote() << "Unsaved drawing of file" << fileId << "not forgotten:" << m_db.lastError();
}

void DrawingStore::save(const QString &path, const QString &baseHash, const QString &scene, const QVariantMap &images) {
    const QString fileId = m_ids.value(path);
    if (fileId.isEmpty()) {
        qCritical().noquote() << "Drawing" << path << "not saved: the workspace does not list it";
        return;
    }
    const auto base = baseHash.isEmpty() ? std::nullopt : std::optional(baseHash);
    const Draft *held = draft(fileId);
    const bool sending = held && std::holds_alternative<Sending>(held->state);
    const bool unanswered = sending || (held && std::holds_alternative<Failed>(held->state));
    // Core may have saved an unanswered request, so later scenes wait.
    const bool follows = unanswered && held->request.baseHash == base;
    Draft next = follows ? *held : Draft{{newId(), base, scene, {}, {}}, {}, Sending{}};
    next.newer = scene == next.request.scene ? std::nullopt : std::optional(scene);
    // More names than its scene shows change nothing about a repeated request.
    for (const auto &[image, file] : images.asKeyValueRange())
        next.request.images[image] = file.toString();
    std::map<QString, QString> entries;
    const QVariantMap shown = Query(&m_client, {"drawing", path}).data().toMap()["entries"].toMap();
    for (const auto &[file, entry] : shown.asKeyValueRange())
        entries[file] = entry.toString();
    if (held) entries.merge(std::map(held->request.entries));
    next.request.entries = std::move(entries);
    const bool underway = follows && sending;
    if (!underway) next.state = Sending{};
    keep(fileId, std::move(next));
    if (!underway) send(fileId);
    emit savesChanged();
}

void DrawingStore::discard(const QString &path) { drop(m_ids.value(path)); }

void DrawingStore::drop(const QString &fileId) {
    if (!draft(fileId)) return;
    forget(fileId);
    m_saves.erase(fileId);
    emit savesChanged();
}

void DrawingStore::restore(const QString &fileId) {
    const Draft *held = draft(fileId);
    if (!held) return;
    const QString last = m_paths.value(fileId);
    const qsizetype suffix = last.indexOf(".excalidraw", last.lastIndexOf('/') + 1, Qt::CaseInsensitive);
    QString path = last;
    for (int i = 1; taken(path, fileId); ++i)
        path = last.left(suffix) + QString(" %1").arg(i) + last.mid(suffix);
    // Core refuses new files that name missing images.
    std::map<QString, QString> images;
    for (const auto &[image, file] : held->request.images)
        if (m_listed && m_listed->contains(m_ids.value(file))) images[image] = currentPath(file);
    m_paths[fileId] = path;
    m_ids[path] = fileId;
    keep(fileId, {{newId(), std::nullopt, held->scene(), images, held->request.entries}, {}, Sending{}});
    send(fileId);
    emit savesChanged();
}

void DrawingStore::resume() {
    for (auto &[fileId, save] : m_saves) {
        auto *held = std::get_if<Draft>(&save);
        if (!held) continue;
        if (auto *sending = std::get_if<Sending>(&held->state)) sending->failures = 0;
        if (!std::holds_alternative<Failed>(held->state)) continue;
        held->state = Sending{};
        send(fileId);
    }
    emit savesChanged();
}

void DrawingStore::send(const QString &fileId) {
    const Draft &held = *draft(fileId);
    const auto &sending = std::get<Sending>(held.state);
    const auto awaited = [this, fileId, id = held.request.requestId] {
        const Draft *held = draft(fileId);
        return held && held->request.requestId == id;
    };
    // None at first, then doubling.
    const int delayMs = (1 << (sending.failures + sending.conflicts)) / 2 * m_retryDelayMs;
    QTimer::singleShot(delayMs, this, [this, fileId, awaited] {
        if (!awaited()) return;
        const QString path = pathOf(fileId);
        const auto done = [this, fileId, path, awaited](const HttpResponse &response) {
            if (!awaited()) return;
            // The file moved before core answered for its old path.
            if (!response.ok() && path != pathOf(fileId)) return send(fileId);
            receive(fileId, response);
        };
        if (path.isEmpty()) return done({0, {}, {}, "The drawing is not in the vault"});
        if (!m_http) return done({0, {}, {}, "No server is configured"});
        api::DrawingSave request = draft(fileId)->request;
        for (auto &[image, file] : request.images)
            file = currentPath(file);
        m_http->postJson(VaultQueries::drawingUrl(path), api::encode(request), this, done);
    });
}

void DrawingStore::receive(const QString &fileId, const HttpResponse &response) {
    QString error = errorOf(response);
    const bool stale = response.error.isEmpty() && response.status == 412;
    const auto live = response.ok() || stale ? api::parse<api::DrawingScene>(response.body, &error) : std::nullopt;
    if (!live) qWarning().noquote() << "Drawing" << pathOf(fileId) << "not saved:" << error;
    if (live && !stale && !draft(fileId)->newer) accept(fileId, *live);
    else proceed(fileId, response, live, error);
    emit savesChanged();
    if (live) m_client.setVersion({"drawing", pathOf(fileId)}, live->hash);
}

void DrawingStore::proceed(const QString &fileId, const HttpResponse &response,
                           const std::optional<api::DrawingScene> &live, const QString &error) {
    const bool answered = response.error.isEmpty();
    const bool busy = isBusy(response);
    const bool refused = answered && response.status / 100 == 4 && !busy;
    Draft next = *draft(fileId);
    auto &sending = std::get<Sending>(next.state);
    const api::DrawingSave &last = next.request;
    auto entries = live ? live->entries : std::map<QString, QString>();
    entries.merge(std::map(last.entries));
    if (live && response.ok()) {
        next = {{newId(), live->hash, next.scene(), last.images, entries}, {}, Sending{}};
    } else if (live) {
        next = {{newId(), last.baseHash, next.scene(), last.images, entries}, {}, Stale{*live}};
    } else if (refused && next.newer) {
        next = {{newId(), last.baseHash, next.scene(), last.images, last.entries}, {}, Sending{}};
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
    keep(fileId, std::move(next));
    if (sends) send(fileId);
}

void DrawingStore::accept(const QString &fileId, const api::DrawingScene &live) {
    forget(fileId);
    auto query = std::make_unique<Query>(&m_client, QStringList{"drawing", pathOf(fileId)});
    const auto fetched = [this, fileId] { release(fileId); };
    connect(query.get(), &Query::stateChanged, this, fetched, Qt::QueuedConnection);
    QMetaObject::invokeMethod(this, fetched, Qt::QueuedConnection);
    m_saves.insert_or_assign(fileId, Saved{live, std::move(query)});
}

// The query now has the save or a later version.
void DrawingStore::release(const QString &fileId) {
    const auto save = m_saves.find(fileId);
    auto *saved = save != m_saves.end() ? std::get_if<Saved>(&save->second) : nullptr;
    const Query *query = saved ? saved->fetching.get() : nullptr;
    if (!query || query->fetchStatus() != Query::FetchStatus::Idle || query->status() != Query::Status::Success) return;
    saved->fetching.reset();
    emit savesChanged();
}

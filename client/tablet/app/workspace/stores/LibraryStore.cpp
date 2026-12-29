#include "LibraryStore.h"
#include "ApiModels.h"
#include "SaveError.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QDebug>
#include <QtCore/QTimer>
#include <algorithm>

using excalidraw::Library;

static constexpr int maxRetries = 3;
// Where the Obsidian plugin keeps its own by default.
static const QString newPath = "Excalidraw/Libraries/local-library.excalidrawlib";

LibraryStore::LibraryStore(HttpClient *http, QueryClient &client, const WorkspaceStore &workspace, int retryDelayMs,
                           QObject *parent)
    : QObject(parent), m_http(http), m_client(client), m_workspace(workspace), m_retryDelayMs(retryDelayMs) {
    follow();
    connect(&workspace, &WorkspaceStore::listed, this, &LibraryStore::follow);
}

std::optional<LibraryStore::Version> LibraryStore::parse(const QByteArray &body, QString *error) {
    const auto file = api::parse<api::LibraryFile>(body, error);
    const auto library = file ? excalidraw::parseLibrary(file->library) : std::nullopt;
    if (!library) return std::nullopt;
    return Version{file->hash, *library};
}

QStringList LibraryStore::readable() const {
    QStringList ids;
    for (const auto &[fileId, file] : m_files)
        if (file.live) ids << fileId;
    const auto order = [this](const QString &fileId) {
        const QString path = m_files.at(fileId).query->key().value(1);
        return std::pair(path.section('/', -1) != "local-library.excalidrawlib", path);
    };
    std::sort(ids.begin(), ids.end(), [&](const QString &a, const QString &b) { return order(a) < order(b); });
    return ids;
}

QList<Library> LibraryStore::shown() const {
    QList<Library> libraries;
    for (const QString &fileId : readable())
        libraries << m_files.at(fileId).shown();
    return libraries;
}

QVariant LibraryStore::library() const {
    const QList<Library> libraries = shown();
    const bool none = m_files.empty() && m_workspace.syncedAt().isValid();
    return libraries.isEmpty() && !none ? QVariant::fromValue(nullptr) : QVariant::fromValue(joined(libraries));
}

void LibraryStore::follow() {
    QHash<QString, QString> paths = m_workspace.filePaths();
    paths.removeIf([](const auto &file) { return !file.value().endsWith(".excalidrawlib", Qt::CaseInsensitive); });
    if (const auto made = m_files.find(newPath); made != m_files.end()) {
        const QString fileId = paths.key(newPath);
        const std::optional<Edit> &edit = made->second.edit;
        // Its answer comes for the path.
        if (edit && (fileId.isEmpty() || edit->sending)) {
            paths.remove(fileId);
            paths[newPath] = newPath;
        } else if (!fileId.isEmpty()) {
            m_files[fileId] = {{}, std::move(made->second.live), std::move(made->second.edit)};
        }
    }
    for (auto file = m_files.begin(); file != m_files.end();)
        file = paths.contains(file->first) ? std::next(file) : m_files.erase(file);
    for (const auto &[fileId, path] : paths.asKeyValueRange()) {
        File &file = m_files[fileId];
        if (file.query) {
            file.query->setKey({"library", path});
            continue;
        }
        file.query = std::make_unique<Query>(&m_client, QStringList{"library", path});
        const auto fetched = [this, fileId = fileId] { take(fileId); };
        connect(file.query.get(), &Query::stateChanged, this, fetched);
        fetched();
    }
    emit libraryChanged();
}

// Shows what the query has once it is newer.
void LibraryStore::take(const QString &fileId) {
    const auto found = m_files.find(fileId);
    if (found == m_files.end() || found->second.edit) return;
    File &file = found->second;
    const QVariantMap data = file.query->data().toMap();
    const bool settled =
        file.query->fetchStatus() == Query::FetchStatus::Idle && file.query->status() == Query::Status::Success;
    if (file.live && (!settled || file.live->hash == data["hash"])) return;
    const auto library = excalidraw::parseLibrary(data["library"].toString());
    if (!library) return;
    file.live = Version{data["hash"].toString(), *library};
    emit libraryChanged();
}

void LibraryStore::save(const Library &library) {
    if (m_files.empty())
        m_files[newPath] = {std::make_unique<Query>(&m_client, QStringList{"library", newPath}),
                            Version{{}, excalidraw::joined({})},
                            {}};
    const QStringList ids = readable();
    const QList<Library> before = shown(), after = split(before, library);
    for (qsizetype i = 0; i < ids.size(); ++i) {
        if (after[i] == before[i]) continue;
        File &file = m_files.at(ids[i]);
        if (!file.edit) file.edit = Edit{file.live->library, {}};
        file.edit->mine = after[i];
        if (!file.edit->sending) send(ids[i]);
    }
    emit libraryChanged();
}

void LibraryStore::resume() {
    for (auto &[fileId, file] : m_files) {
        if (!file.edit || file.edit->sending) continue;
        file.edit->failures = 0;
        send(fileId);
    }
}

void LibraryStore::send(const QString &fileId) {
    m_files.at(fileId).edit->sending = true;
    // None at first, then doubling.
    const int delayMs = (1 << m_files.at(fileId).edit->failures) / 2 * m_retryDelayMs;
    QTimer::singleShot(delayMs, this, [this, fileId] {
        const auto found = m_files.find(fileId);
        if (found == m_files.end() || !found->second.edit) return;
        const File &file = found->second;
        const auto done = [this, fileId, sent = file.edit->mine](const HttpResponse &response) {
            receive(fileId, sent, response);
        };
        if (!m_http) return done({0, {}, {}, "No server is configured"});
        const QString &hash = file.live->hash;
        const api::LibrarySave request{hash.isEmpty() ? std::nullopt : std::optional(hash), toJson(file.edit->mine)};
        m_http->postJson(VaultQueries::libraryUrl(file.query->key().value(1)), api::encode(request), this, done);
    });
}

void LibraryStore::receive(const QString &fileId, const Library &sent, const HttpResponse &response) {
    const auto found = m_files.find(fileId);
    if (found == m_files.end() || !found->second.edit) return;
    File &file = found->second;
    Edit &edit = *file.edit;
    const bool answered = response.error.isEmpty();
    QString error = errorOf(response);
    auto live = response.ok() || (answered && response.status == 412) ? parse(response.body, &error) : std::nullopt;
    // The file made is gone, so new items make another.
    if (answered && response.status == 404 && fileId == newPath && !file.live->hash.isEmpty())
        live = Version{{}, excalidraw::joined({})};
    edit.sending = false;
    if (live) {
        edit = {live->library, merged(response.ok() ? sent : edit.base, edit.mine, live->library)};
        file.live = live;
        if (edit.mine == edit.base) file.edit.reset();
        else send(fileId);
        m_client.setVersion(file.query->key(), live->hash);
    } else if ((!answered || isBusy(response)) && edit.failures < maxRetries) {
        ++edit.failures;
        send(fileId);
    } else {
        qWarning().noquote() << "Library" << file.query->key().value(1) << "not saved:" << error;
        emit failed(error);
    }
    if (fileId == newPath && !m_workspace.file(newPath).isEmpty()) follow();
    else emit libraryChanged();
}

#include "LibraryStore.h"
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

LibraryStore::LibraryStore(HttpClient *http, QueryClient &client, Database &db, const WorkspaceStore &workspace,
                           int retryDelayMs, QObject *parent)
    : QObject(parent), m_http(http), m_client(client), m_db(db), m_workspace(workspace), m_retryDelayMs(retryDelayMs) {
    restore();
    follow(true);
    connect(&workspace, &WorkspaceStore::listed, this, [this] { follow(); });
}

std::optional<LibraryStore::Version> LibraryStore::parse(const QByteArray &body, QString *error) {
    const auto file = api::parse<api::LibraryFile>(body, error);
    const auto library = file ? excalidraw::parseLibrary(file->library) : std::nullopt;
    if (!library) return std::nullopt;
    return Version{file->hash, *library};
}

api::LibrarySave LibraryStore::requestFor(const File &file) {
    const QString &hash = file.live->hash;
    return {hash.isEmpty() ? std::nullopt : std::optional(hash), toJson(file.edit->mine)};
}

void LibraryStore::restore() {
    const auto rows = m_db.query("SELECT file_id, request, base FROM library");
    if (!rows) qCritical().noquote() << "Unsaved libraries unreadable:" << m_db.lastError();
    for (const QVariantList &row : rows.value_or(QList<QVariantList>())) {
        const auto request = api::parse<api::LibrarySave>(row[1].toByteArray());
        const auto mine = request ? excalidraw::parseLibrary(request->library) : std::nullopt;
        const auto base = excalidraw::parseLibrary(row[2].toString());
        if (mine && base)
            m_files[row[0].toString()] = {
                {}, Version{request->baseHash.value_or(QString()), *base}, Edit{*base, *mine}};
        else qCritical().noquote() << "Unsaved library of file" << row[0].toString() << "left as it is";
    }
}

void LibraryStore::keep(const QString &fileId) {
    const File &file = m_files.at(fileId);
    if (!m_db.exec("REPLACE INTO library(file_id, request, base) VALUES(?, ?, ?)",
                   {fileId, api::encode(requestFor(file)), toJson(file.edit->base)}))
        qCritical().noquote() << "Unsaved library of file" << fileId << "not kept:" << m_db.lastError();
}

void LibraryStore::forget(const QString &fileId) {
    if (!m_db.exec("DELETE FROM library WHERE file_id = ?", {fileId}))
        qCritical().noquote() << "Unsaved library of file" << fileId << "not forgotten:" << m_db.lastError();
}

QStringList LibraryStore::readable() const {
    QStringList ids;
    for (const auto &[fileId, file] : m_files)
        if (file.live && file.query) ids << fileId;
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

QVariantMap LibraryStore::images() const {
    QVariantMap images;
    const QVariantMap files = library().value<Library>().files();
    for (const auto &[fileId, path] : files.asKeyValueRange())
        if (const QVariant picture = m_workspace.file(path.toString()).value("picture"); picture.isValid())
            images.insert(fileId, picture);
    return images;
}

void LibraryStore::follow(bool isCached) {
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
            m_files[fileId] = {{}, std::move(made->second.live), edit};
            if (edit) keep(fileId);
        }
    }
    for (auto file = m_files.begin(); file != m_files.end();) {
        if (paths.contains(file->first) || (isCached && file->first != newPath)) {
            ++file;
            continue;
        }
        forget(file->first);
        file = m_files.erase(file);
    }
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
        if (file.edit) send(fileId);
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

void LibraryStore::save(const Library &library, const QVariantMap &imagePaths) {
    const auto edited = withFiles(this->library().value<Library>(), library, imagePaths);
    if (!edited) return emit refused();
    if (m_files.empty())
        m_files[newPath] = {std::make_unique<Query>(&m_client, QStringList{"library", newPath}),
                            Version{{}, excalidraw::joined({})},
                            {}};
    const QStringList ids = readable();
    const QList<Library> before = shown(), after = split(before, *edited);
    for (qsizetype i = 0; i < ids.size(); ++i) {
        if (after[i] == before[i]) continue;
        File &file = m_files.at(ids[i]);
        if (!file.edit) file.edit = Edit{file.live->library, {}};
        file.edit->mine = after[i];
        keep(ids[i]);
        if (!file.edit->sending) send(ids[i]);
    }
    emit libraryChanged();
}

void LibraryStore::resume() {
    for (auto &[fileId, file] : m_files) {
        if (!file.query || !file.edit || file.edit->sending) continue;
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
        m_http->postJson(VaultQueries::libraryUrl(file.query->key().value(1)), api::encode(requestFor(file)), this,
                         done);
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
        if (edit.mine == edit.base) {
            file.edit.reset();
            forget(fileId);
        } else {
            keep(fileId);
            send(fileId);
        }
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

#include "LibraryStore.h"
#include "WorkspaceStore.h"
#include <algorithm>

using excalidraw::Library;

LibraryStore::LibraryStore(QueryClient &client, const WorkspaceStore &workspace, QObject *parent)
    : QObject(parent), m_client(client) {
    follow(workspace);
    connect(&workspace, &WorkspaceStore::listed, this, [this, &workspace] { follow(workspace); });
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

QVariant LibraryStore::library() const {
    QList<Library> libraries;
    for (const QString &fileId : readable())
        libraries << m_files.at(fileId).live->library;
    return libraries.isEmpty() ? QVariant::fromValue(nullptr) : QVariant::fromValue(joined(libraries));
}

void LibraryStore::follow(const WorkspaceStore &workspace) {
    QHash<QString, QString> paths = workspace.filePaths();
    paths.removeIf([](const auto &file) { return !file.value().endsWith(".excalidrawlib", Qt::CaseInsensitive); });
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
    if (found == m_files.end()) return;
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

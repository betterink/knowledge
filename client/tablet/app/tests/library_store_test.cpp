#include "FakeCore.h"
#include "InstanceCache.h"
#include "LibraryStore.h"
#include "SceneLibrary.h"
#include "TestSupport.h"
#include "VaultEvents.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <map>
#include <memory>

namespace {

using excalidraw::Library, excalidraw::LibraryItem;

const QString local = "Z/local-library.excalidrawlib", arrows = "A b/Arrows.excalidrawlib", note = "Note.md";

QJsonObject item(const QString &id) {
    const QJsonObject box{{"id", id}, {"type", "rectangle"}, {"x", 0}, {"y", 0}, {"width", 40}, {"height", 20}};
    return {{"id", id}, {"status", "unpublished"}, {"created", 1}, {"elements", QJsonArray{box}}};
}

QString libraryOf(const QStringList &ids) {
    QJsonArray items;
    for (const QString &id : ids)
        items.append(item(id));
    return toJson(Library{{{"type", "excalidrawlib"}, {"version", 2}, {"source", "plugin"}, {"libraryItems", items}}});
}

QString namesOf(const Library &library) {
    QStringList names;
    for (const LibraryItem &each : library.items())
        names << each.id;
    return names.join(" ");
}

// Holds library files as core does.
struct Vault {
    struct File {
        QString id, library;
        int version = 0;
    };
    FakeCore core;
    HttpClient http{core.url()};
    std::map<QString, File> files{
        {arrows, {"arrows-id", libraryOf({"arrow", "box"})}}, {local, {"local-id", libraryOf({"box"})}}, {note, {}}};
    Vault() {
        core.answer = [this](const CoreRequest &request) {
            if (request.path == "/v1/workspace") return CoreAnswer{200, listing()};
            const QString path = QString::fromUtf8(QByteArray::fromPercentEncoding(request.path)).mid(14);
            check(request.path.startsWith("/v1/libraries/") && path != note, "only libraries are fetched");
            return files.count(path) ? CoreAnswer{200, live(path)} : CoreAnswer{404, R"({"message":"No such file"})"};
        };
    }
    void write(const QString &path, const QString &library) {
        files[path].library = library;
        ++files[path].version;
    }
    QString hash(const QString &path) { return files[path].id + QString::number(files[path].version); }
    QByteArray live(const QString &path) {
        const QJsonObject file{{"path", path}, {"hash", hash(path)}, {"library", files[path].library}};
        return QJsonDocument(file).toJson(QJsonDocument::Compact);
    }
    QByteArray listing() const {
        QJsonArray children;
        for (const auto &[path, file] : files)
            children.append(
                QJsonObject{{"kind", "attachment"},
                            {"path", path},
                            {"name", path},
                            {"parent", ""},
                            {"format", path == note ? "MARKDOWN" : "EXCALIDRAW_LIBRARY"},
                            {"metadata", QJsonObject{{"kind", "plain"}}},
                            {"version", QJsonObject{{"id", file.id}, {"hash", "h"}, {"size", 1}, {"modified", 0}}}});
        const QJsonObject root{{"path", ""},       {"name", "vault"},    {"parent", {}},
                               {"folderNote", {}}, {"format", "FOLDER"}, {"children", children}};
        return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
    }
};

// The app with the vault open.
struct Run {
    QTemporaryDir directory;
    QString error;
    std::unique_ptr<Database> cache = openInstanceCache(directory.path(), "aa11", &error);
    QueryClient client;
    WorkspaceStore workspace;
    LibraryStore store;
    explicit Run(Vault &vault) : client(&vault.http, *cache, 1 << 20, 5), workspace(client), store(client, workspace) {
        VaultQueries::defineLibraries(client);
        refresh();
    }
    void refresh() {
        workspace.refresh();
        waitUntil([this] { return workspace.syncState() == WorkspaceStore::SyncState::Synced; });
    }
    Library library() const { return store.library().value<Library>(); }
    bool shows(const QString &names) const {
        return waitUntil([&] { return namesOf(library()) == names; }, 2000);
    }
};

void loading() {
    Vault vault;
    Run run(vault);
    check(run.shows("box arrow"), "all libraries of the vault show as one, the local one first");
    vault.write(arrows, libraryOf({"star"}));
    VaultEvents events(nullptr);
    VaultQueries::follow(events, run.client);
    api::VaultChange change;
    change.upserted[arrows].hash = vault.hash(arrows);
    emit events.changed(change);
    check(run.shows("box star"), "a library changed in the vault is fetched again");
    vault.files["Moved.excalidrawlib"] = vault.files[arrows];
    vault.files.erase(arrows);
    run.refresh();
    vault.write("Moved.excalidrawlib", libraryOf({"moon"}));
    run.client.invalidate({"library"});
    check(run.shows("box moon"), "a renamed one is followed");
    vault.files.erase(local);
    run.refresh();
    check(run.shows("moon"), "a deleted one is gone");
    vault.files.erase("Moved.excalidrawlib");
    run.refresh();
    check(!run.store.library().isValid() || run.store.library().isNull(), "without any there is no library");
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    loading();
    return failures ? 1 : 0;
}

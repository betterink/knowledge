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
#include <utility>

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

// Ids, each with its name if it has one.
QString namesOf(const Library &library) {
    QStringList names;
    for (const LibraryItem &each : library.items())
        names << each.id + (each.name.isEmpty() ? "" : "=" + each.name);
    return names.join(" ");
}

// Holds library files as core does; scripted answers go first.
struct Vault {
    struct File {
        QString id, library;
        int version = 0;
    };
    FakeCore core;
    HttpClient http{core.url()};
    std::map<QString, File> files{
        {arrows, {"arrows-id", libraryOf({"arrow", "box"})}}, {local, {"local-id", libraryOf({"box"})}}, {note, {}}};
    QList<CoreAnswer> script;
    // The path of each save.
    QStringList saves;
    // Replies to lose after the library is saved.
    int lost = 0;
    // Runs once, while the next save is with core.
    std::function<void()> during;
    Vault() {
        core.answer = [this](const CoreRequest &request) {
            if (request.path == "/v1/workspace") return CoreAnswer{200, listing()};
            const QString path = QString::fromUtf8(QByteArray::fromPercentEncoding(request.path)).mid(14);
            if (request.method == "POST") return save(path, request.body);
            check(request.path.startsWith("/v1/libraries/") && path != note, "only libraries are fetched");
            return files.count(path) ? CoreAnswer{200, live(path)} : CoreAnswer{404, R"({"message":"No such file"})"};
        };
    }
    CoreAnswer save(const QString &path, const QByteArray &body) {
        saves << path;
        if (during) std::exchange(during, {})();
        if (!script.isEmpty()) return script.takeFirst();
        if (!files.count(path)) return {404, R"({"message":"No such file"})"};
        const auto sent = api::parse<api::LibrarySave>(body).value_or(api::LibrarySave{});
        if (excalidraw::parseLibrary(sent.library) != held(path)) {
            if (sent.baseHash != hash(path)) return {412, live(path)};
            write(path, sent.library);
        }
        return lost-- > 0 ? CoreAnswer{} : CoreAnswer{200, live(path)};
    }
    void write(const QString &path, const QString &library) {
        files[path].library = library;
        ++files[path].version;
    }
    void write(const QString &path, const Library &library) { write(path, toJson(library)); }
    QString hash(const QString &path) { return files[path].id + QString::number(files[path].version); }
    std::optional<Library> held(const QString &path) { return excalidraw::parseLibrary(files[path].library); }
    QString names(const QString &path) { return namesOf(held(path).value_or(Library{})); }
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
    QStringList failures;
    explicit Run(Vault &vault)
        : client(&vault.http, *cache, 1 << 20, 5), workspace(client), store(&vault.http, client, workspace, 5) {
        VaultQueries::defineLibraries(client);
        QObject::connect(&store, &LibraryStore::failed, [this](const QString &why) { failures << why; });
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

void saving() {
    Vault vault;
    Run run(vault);
    run.shows("box arrow");
    run.store.save(run.library().renamed("arrow", "Up"));
    check(namesOf(run.library()) == "box arrow=Up", "an edit shows at once");
    check(waitUntil([&] { return vault.names(arrows) == "arrow=Up box"; }) && vault.saves == QStringList{arrows}
              && vault.held(arrows)->json["source"] == "plugin",
          "and is saved to the item's file only, with all else in it");

    // Made while the first is on its way.
    vault.during = [&] { run.store.save(run.library().without("arrow")); };
    run.store.save(collected(run.library(), run.library().items()[0].elements, 1, 1));
    const QString made = run.library().items()[0].id;
    check(waitUntil([&] { return vault.names(local) == made + " box" && vault.names(arrows) == "box"; }),
          "a new item goes to the local library, and edits made meanwhile are saved too");
    check(run.shows(made + " box") && run.failures.isEmpty(), "what is shown stays");

    vault.saves.clear();
    vault.during = [&] { run.store.save(run.library().renamed(made, "Second")); };
    run.store.save(run.library().renamed(made, "First"));
    check(waitUntil([&] { return vault.names(local) == made + "=Second box"; }) && vault.saves.size() == 2,
          "a file has one save on its way at a time");
}

void merging() {
    Vault vault;
    Run run(vault);
    run.shows("box arrow");
    vault.write(local, vault.held(local)->renamed("box", "Theirs"));
    vault.write(arrows, libraryOf({"star", "arrow", "box"}));
    run.store.save(run.library().without("arrow"));
    check(waitUntil([&] { return vault.names(arrows) == "star box"; }), "an edit is merged into a file changed since");
    check(vault.names(local) == "box=Theirs" && vault.saves == QStringList{arrows, arrows}, "the other is left alone");

    vault.lost = 1;
    run.store.save(collected(run.library(), run.library().items()[0].elements, 1, 1));
    const QString made = run.library().items()[0].id;
    check(waitUntil([&] { return vault.saves.size() == 5; }) && run.shows(made + " box=Theirs star")
              && vault.names(local) == made + " box=Theirs",
          "a save whose answer is lost is not made twice");
}

void failing() {
    Vault vault;
    Run run(vault);
    run.shows("box arrow");
    vault.script = {{}, {}, {}, {}};
    run.store.save(run.library().without("arrow"));
    check(waitUntil([&] { return !run.failures.isEmpty(); }) && vault.saves.size() == 4,
          "a save without an answer is tried again before it fails");
    run.client.invalidate({"library"});
    check(namesOf(run.library()) == "box", "the edit is kept");
    vault.files["Moved.excalidrawlib"] = vault.files[arrows];
    vault.files.erase(arrows);
    run.refresh();
    run.store.resume();
    check(waitUntil([&] { return vault.names("Moved.excalidrawlib") == "box"; }),
          "and saved later, where the file is now");

    vault.script = {{409, R"({"message":"Library could not be saved, send it again: x"})"},
                    {409, R"({"message":"Publication is disabled"})"}};
    vault.saves.clear();
    run.store.save(run.library().without("box"));
    check(waitUntil([&] { return run.failures.size() == 2; }) && run.failures.last() == "Publication is disabled",
          "a busy file is tried again, a refusal is told");

    vault.script = {{500, ""}};
    run.store.resume();
    check(waitUntil([&] { return run.failures.size() == 3; }) && run.failures.last() == "HTTP 500",
          "an answer without a message tells its status");
}

void refetching() {
    Vault vault;
    Run run(vault);
    run.shows("box arrow");
    vault.script = {{409, R"({"message":"Publication is disabled"})"}};
    run.store.save(run.library().without("arrow"));
    waitUntil([&] { return !run.failures.isEmpty(); });
    vault.write(arrows, libraryOf({"star", "arrow", "box"}));
    const Query seen(&run.client, {"library", arrows});
    run.client.invalidate({"library"});
    check(waitUntil([&] { return seen.data().toMap()["hash"] == vault.hash(arrows); }) && run.shows("box"),
          "a changed file is fetched while an edit is kept");
    run.store.resume();
    check(waitUntil([&] { return vault.names(arrows) == "star box"; }), "which is then merged into it");
}

void vanishing() {
    Vault vault;
    Run run(vault);
    run.shows("box arrow");
    const Vault::File file = vault.files[arrows];
    vault.during = [&] {
        vault.files.erase(arrows);
        run.workspace.refresh();
        check(run.shows("box"), "a file is deleted while it is saved");
        vault.files[arrows] = file;
        run.workspace.refresh();
        check(run.shows("box arrow"), "and made again");
    };
    run.store.save(run.library().renamed("arrow", "Late"));
    check(waitUntil([&] { return !vault.saves.isEmpty() && !vault.during; }), "the save is sent");
    run.refresh();
    check(run.shows("box arrow") && run.failures.isEmpty(), "an edit goes with its deleted file");
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    loading();
    saving();
    merging();
    failing();
    refetching();
    vanishing();
    return failures ? 1 : 0;
}

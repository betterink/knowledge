#include "FakeCore.h"
#include "InkDatabase.h"
#include "InstanceCache.h"
#include "LibraryStore.h"
#include "SceneLibrary.h"
#include "TestSupport.h"
#include "VaultEvents.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <map>
#include <memory>
#include <utility>

namespace {

using excalidraw::Library, excalidraw::LibraryItem;

const QString local = "Z/local-library.excalidrawlib", arrows = "A b/Arrows.excalidrawlib", note = "Note.md",
              photo = "Media/Photo.png";
// Where plugin 2.30.1 keeps its own unless its settings say otherwise.
const QString first = "Excalidraw/Libraries/local-library.excalidrawlib";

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
    // Leaves every request unanswered.
    bool isDown = false;
    Vault() {
        core.answer = [this](const CoreRequest &request) {
            if (isDown) return CoreAnswer{};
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
        const auto sent = api::parse<api::LibrarySave>(body).value_or(api::LibrarySave{});
        if (!files.count(path) && sent.baseHash) return {404, R"({"message":"No such file"})"};
        if (!files.count(path)) files[path] = {"made-id", sent.library};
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
    std::optional<Library> held(const QString &path) const {
        return files.count(path) ? excalidraw::parseLibrary(files.at(path).library) : std::nullopt;
    }
    QString names(const QString &path) const { return namesOf(held(path).value_or(Library{})); }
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
                            {"format", path == note    ? "MARKDOWN"
                                       : path == photo ? "IMAGE_PNG"
                                                       : "EXCALIDRAW_LIBRARY"},
                            {"metadata", QJsonObject{{"kind", "plain"}}},
                            {"version", QJsonObject{{"id", file.id}, {"hash", "h"}, {"size", 1}, {"modified", 0}}}});
        const QJsonObject root{{"path", ""},       {"name", "vault"},    {"parent", {}},
                               {"folderNote", {}}, {"format", "FOLDER"}, {"children", children}};
        return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
    }
};

// One run of the app with the vault open.
struct Run {
    const QTemporaryDir own;
    // Runs that share one follow each other.
    const QString directory;
    QString error;
    std::unique_ptr<Database> cache, ink;
    QueryClient client;
    WorkspaceStore workspace;
    LibraryStore store;
    QStringList failures;
    explicit Run(Vault &vault, const QString &shared = {})
        : directory(shared.isEmpty() ? own.path() : shared), cache(openInstanceCache(directory, "aa11", &error)),
          ink(openInkDatabase(directory, "aa11", &error)), client(&vault.http, *cache, 1 << 20, 5),
          workspace(defined(client)), store(&vault.http, client, *ink, workspace, 5) {
        QObject::connect(&store, &LibraryStore::failed, [this](const QString &why) { failures << why; });
        if (!vault.isDown) refresh();
    }
    // Before a store asks for one.
    static QueryClient &defined(QueryClient &client) {
        VaultQueries::defineLibraries(client);
        return client;
    }
    void refresh() {
        workspace.refresh();
        waitUntil([this] { return workspace.syncState() == WorkspaceStore::SyncState::Synced; });
    }
    // As main.cpp does once core answers.
    void reconnect() {
        client.invalidate({});
        store.resume();
    }
    Library library() const { return store.library().value<Library>(); }
    // Whether no edit is left for another run.
    bool settles() const {
        return waitUntil([this] { return ink->query("SELECT 1 FROM library")->isEmpty(); });
    }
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
    check(!run.store.library().isNull() && run.library().items().isEmpty(), "without any there is an empty library");
    vault.files["Broken.excalidrawlib"] = {"broken-id", "{"};
    run.refresh();
    check(run.store.library().isNull(), "one that cannot be read is no library");
    const QTemporaryDir unused;
    const auto cache = openInstanceCache(unused.path(), "bb22", &run.error);
    QueryClient offline(nullptr, *cache, 1 << 20, 5);
    const WorkspaceStore unlisted(offline);
    check(LibraryStore(nullptr, offline, *run.ink, unlisted).library().isNull(),
          "nor is there one before core lists the vault");
}

// A vault without a library.
struct Bare : Vault {
    Bare() { files = {{note, {}}}; }
};

Library adding(const Library &library, quint32 seed) {
    return collected(library, {{item("box")["elements"][0].toObject()}}, 1, seed);
}

void creating() {
    Bare vault;
    Run run(vault);
    run.store.save(adding(run.library(), 1));
    const QString made = namesOf(run.library());
    check(!made.isEmpty(), "a first item shows at once");
    check(waitUntil([&] { return vault.names(first) == made; }) && vault.saves == QStringList{first},
          "and makes the plugin's own library file");
    check(run.shows(made), "it stays until core lists the file");
    run.refresh();
    check(run.shows(made), "and then");
    run.store.save(adding(run.library(), 2));
    check(waitUntil([&] { return vault.names(first).endsWith(" " + made); }) && vault.saves.size() == 2,
          "the next item goes to the file made");
    vault.files.erase(first);
    run.refresh();
    check(run.shows("") && run.failures.isEmpty(), "a deleted file leaves an empty library");
}

void creatingAgainstOthers() {
    Bare vault;
    Run run(vault);
    // Listed before core answers, and edited meanwhile.
    QString made;
    vault.during = [&] {
        made = namesOf(run.library());
        vault.files[first] = {"made-id", toJson(run.library())};
        run.refresh();
        run.store.save(run.library().renamed(made, "Mine"));
    };
    run.store.save(adding(run.library(), 1));
    check(waitUntil([&] { return vault.names(first) == made + "=Mine"; }) && run.shows(made + "=Mine"),
          "an edit made while the file is created is saved into it");
    check(vault.saves == QStringList{first, first} && run.failures.isEmpty(), "with one save each");

    Bare taken;
    Run other(taken);
    taken.during = [&] { taken.files[first] = {"desktop-id", libraryOf({"star"})}; };
    other.store.save(adding(other.library(), 1));
    check(waitUntil([&] { return taken.names(first) == made + " star"; }) && other.shows(made + " star"),
          "a library made there first keeps its items");
    other.refresh();
    check(other.shows(made + " star"), "and is followed once listed");
}

void creatingLater() {
    Bare vault;
    Run run(vault);
    vault.script = {{409, R"({"message":"Publication is disabled"})"}};
    run.store.save(adding(run.library(), 1));
    const QString made = namesOf(run.library());
    check(waitUntil([&] { return run.failures == QStringList{"Publication is disabled"}; }), "a refusal is told");
    run.refresh();
    check(namesOf(run.library()) == made, "the item is kept while there is no file");
    vault.files[arrows] = {"arrows-id", libraryOf({"star"})};
    run.refresh();
    check(run.shows(made + " star"), "beside a library made elsewhere");
    vault.lost = 1;
    run.store.resume();
    check(waitUntil([&] { return vault.names(first) == made; }) && vault.names(arrows) == "star", "and saved later");
    check(waitUntil([&] { return vault.saves.size() == 3; }) && run.shows(made + " star") && vault.names(first) == made,
          "once, though the answer is lost");
}

void creatingAgain() {
    for (const bool renamed : {false, true}) {
        Bare vault;
        Run run(vault);
        run.store.save(adding(run.library(), 1));
        const QString made = namesOf(run.library());
        check(waitUntil([&] { return vault.names(first) == made; }), "a library is made");
        // Gone before core lists it.
        vault.during = [&] {
            if (renamed) vault.files["Moved.excalidrawlib"] = {"moved-id", vault.files[first].library};
            vault.files.erase(first);
        };
        run.store.save(adding(run.library(), 2));
        const QString added = namesOf(run.library()).section(' ', 0, 0);
        check(waitUntil([&] { return vault.names(first) == added; }) && run.failures.isEmpty(),
              "a new item makes the file again when it is gone, without the items that went with it");
        run.refresh();
        check(run.shows(renamed ? added + " " + made : added), "beside the file if it was renamed");
        check(vault.saves.size() == 3, "with one more save");
    }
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

void restarting() {
    Vault vault;
    const QTemporaryDir directory;
    QString made;
    {
        Run run(vault, directory.path());
        run.shows("box arrow");
        vault.isDown = true;
        run.store.save(run.library().renamed("arrow", "Up"));
        run.store.save(adding(run.library(), 1));
        made = run.library().items()[0].id;
        check(waitUntil([&] { return run.failures.size() == 2; }), "edits of two files are not saved");
    }
    {
        Run run(vault, directory.path());
        check(namesOf(run.library()) == made + " box arrow=Up", "unsaved edits survive a restart without core");
        check(waitUntil([&] { return run.failures.size() == 2; }), "which are sent again");
        run.store.save(run.library().without("box"));
        check(waitUntil([&] { return run.failures.size() == 4; }), "nor is a later one saved");
    }
    vault.isDown = false;
    vault.write(arrows, libraryOf({"star", "arrow", "box"}));
    {
        Run run(vault, directory.path());
        run.reconnect();
        check(waitUntil([&] { return vault.names(arrows) == "star arrow=Up" && vault.names(local) == made; }),
              "once core answers they are merged into what changed since");
        check(run.shows(made + " star arrow=Up") && run.settles() && run.failures.isEmpty(), "and shown with it");
        check(vault.saves.count(local) == 1, "a file that did not change takes them at once");
    }
    vault.saves.clear();
    vault.write(arrows, libraryOf({"star"}));
    Run run(vault, directory.path());
    run.reconnect();
    check(run.shows(made + " star") && vault.saves.isEmpty(), "a saved edit is not kept");
}

void restartingWithoutFile() {
    Bare vault;
    const QTemporaryDir directory;
    QString made;
    {
        Run run(vault, directory.path());
        vault.isDown = true;
        run.store.save(adding(run.library(), 1));
        made = namesOf(run.library());
        check(waitUntil([&] { return !run.failures.isEmpty(); }), "the first library is not made");
    }
    {
        Run run(vault, directory.path());
        check(!made.isEmpty() && namesOf(run.library()) == made, "its item survives a restart");
    }
    vault.isDown = false;
    vault.files[first] = {"desktop-id", libraryOf({"star"})};
    {
        Run run(vault, directory.path());
        run.reconnect();
        check(waitUntil([&] { return vault.names(first) == made + " star"; }) && run.shows(made + " star")
                  && run.settles(),
              "and joins the library made there meanwhile");
    }
    const Run run(vault, directory.path());
    check(run.shows(made + " star") && vault.names(first) == made + " star", "once");
}

void restartingWithoutListing() {
    Vault vault;
    const QTemporaryDir directory;
    {
        Run run(vault, directory.path());
        run.shows("box arrow");
        vault.isDown = true;
        run.store.save(run.library().without("arrow"));
        check(waitUntil([&] { return !run.failures.isEmpty(); }), "an edit is not saved");
    }
    check(QDir(directory.filePath("cache")).removeRecursively(), "the cached vault is lost");
    vault.isDown = false;
    {
        Run run(vault, directory.path());
        check(waitUntil([&] { return vault.names(arrows) == "box"; }) && run.settles(),
              "the edit is sent once the vault is listed");
    }
    vault.write(arrows, libraryOf({"arrow", "box"}));
    {
        Run run(vault, directory.path());
        run.reconnect();
        run.shows("box arrow");
        vault.isDown = true;
        run.store.save(run.library().without("arrow"));
        check(waitUntil([&] { return !run.failures.isEmpty(); }), "another is not saved");
    }
    vault.isDown = false;
    const Vault::File file = vault.files[arrows];
    vault.files.erase(arrows);
    {
        const Run run(vault, directory.path());
        check(run.settles(), "an edit kept for a deleted file goes with it");
    }
    vault.files[arrows] = file;
    Run run(vault, directory.path());
    run.reconnect();
    check(run.shows("box arrow") && vault.names(arrows) == "arrow box", "also when the file is back");
}

void picturing() {
    Vault vault;
    vault.files[photo] = {"photo-id", {}};
    Run run(vault);
    run.shows("box arrow");
    int refusals = 0;
    QObject::connect(&run.store, &LibraryStore::refused, [&] { ++refusals; });
    const QJsonObject image{{"id", "i"},   {"type", "image"}, {"x", 0},           {"y", 0},
                            {"width", 40}, {"height", 20},    {"fileId", "photo"}};
    const Library added = collected(run.library(), {{image}}, 1, 1);
    const QString made = added.items()[0].id;
    run.store.save(added, {{"other", photo}});
    check(refusals == 1 && namesOf(run.library()) == "box arrow" && run.settles(),
          "an image that is no file of the vault is refused");
    run.store.save(added, {{"photo", photo}});
    check(waitUntil([&] { return vault.names(local) == made + " box"; })
              && vault.held(local)->files() == QVariantMap{{"photo", photo}},
          "one of the vault is saved with its path");
    const QVariantMap shown{{"photo", run.workspace.file(photo)["picture"]}};
    check(shown["photo"].isValid() && run.store.images() == shown, "from which it is shown");
    run.store.save(run.library().renamed(made, "Photo"));
    check(waitUntil([&] { return vault.names(local) == made + "=Photo box"; }) && refusals == 1,
          "it does not hold up edits in another drawing");
    vault.files.erase(photo);
    run.refresh();
    check(run.store.images().isEmpty(), "nothing is shown once its file is gone");
}

void restartingWithOldListing() {
    Vault vault;
    const QTemporaryDir directory;
    const QString cached = directory.filePath("cache/aa11.db"), old = directory.filePath("old.db");
    { const Run run(vault, directory.path()); }
    check(QFile::copy(cached, old), "a listing is cached");
    vault.files["New.excalidrawlib"] = {"new-id", libraryOf({"moon"})};
    {
        Run run(vault, directory.path());
        run.shows("box arrow moon");
        vault.isDown = true;
        run.store.save(run.library().renamed("moon", "Mine"));
        check(waitUntil([&] { return !run.failures.isEmpty(); }), "an edit of a file listed later is not saved");
    }
    check(QFile::remove(cached) && QFile::copy(old, cached), "the later listing is lost");
    { const Run run(vault, directory.path()); }
    vault.isDown = false;
    const Run run(vault, directory.path());
    check(waitUntil([&] { return vault.names("New.excalidrawlib") == "moon=Mine"; }) && run.settles(),
          "the edit waits until core lists its file");
}

} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    loading();
    creating();
    creatingAgainstOthers();
    creatingLater();
    creatingAgain();
    saving();
    merging();
    failing();
    refetching();
    vanishing();
    restarting();
    restartingWithoutFile();
    restartingWithoutListing();
    picturing();
    restartingWithOldListing();
    return failures ? 1 : 0;
}

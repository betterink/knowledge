#include "DrawingStore.h"
#include "FakeCore.h"
#include "InkDatabase.h"
#include "InstanceCache.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <algorithm>
#include <memory>
#include <utility>

namespace {

using State = DrawingStore::State;

const QString path = "N/A b.excalidraw.md", renamed = "Moved/B.excalidraw.md";
const CoreAnswer busy{409, R"({"status":409,"message":"Drawing could not be saved, send it again: N/A b"})"};

// Holds one drawing as core does. Scripted answers go first and save nothing.
struct Drawings {
    FakeCore core;
    HttpClient http{core.url()};
    // The drawing's path; empty once it is deleted.
    QString at = path, id = "drawing-id";
    // Another drawing's path.
    QString other = "Other.excalidraw.md";
    QString hash = "h0", scene = "old";
    // The image files that the drawing lists; a core without any omits the key.
    std::map<QString, QString> images;
    // What else it lists, such as an equation.
    std::map<QString, QString> entries;
    QList<CoreAnswer> script;
    QList<api::DrawingSave> saves;
    // Replies to lose after the scene is saved.
    int lost = 0;
    // Runs once, while the next save is with core.
    std::function<void()> during;
    Drawings() {
        core.answer = [this](const CoreRequest &request) {
            if (request.path == "/v1/workspace") return CoreAnswer{200, listing()};
            const QByteArray named = QByteArray::fromPercentEncoding(request.path);
            const bool isKnown = QList{path, renamed, at}.contains(QString::fromUtf8(named.mid(13)));
            check((named.startsWith("/v1/drawings/") && isKnown) || request.method == "POST",
                  "a request names its drawing");
            if (at.isEmpty() || named != "/v1/drawings/" + at.toUtf8()) {
                if (during) std::exchange(during, {})();
                const auto save = api::parse<api::DrawingSave>(request.body);
                if (at.isEmpty() && save && !save->baseHash) return create(QString::fromUtf8(named.mid(13)), *save);
                return CoreAnswer{404, R"({"status":404,"message":"No such file"})"};
            }
            return request.method == "GET" ? CoreAnswer{200, live()} : answer(request.body);
        };
    }
    CoreAnswer create(const QString &path, const api::DrawingSave &save) {
        if (!script.isEmpty()) return script.takeFirst();
        at = path;
        id = "new-id";
        write(save.scene);
        images = save.images;
        entries = save.entries;
        return lost-- > 0 ? CoreAnswer{} : CoreAnswer{200, live()};
    }
    CoreAnswer answer(const QByteArray &body) {
        saves << api::parse<api::DrawingSave>(body).value_or(api::DrawingSave{});
        const api::DrawingSave &save = saves.last();
        if (during) std::exchange(during, {})();
        if (!script.isEmpty()) return script.takeFirst();
        if (save.scene != scene && save.baseHash != hash) return {412, live()};
        if (save.scene != scene) {
            write(save.scene);
            images = save.images;
        }
        return lost-- > 0 ? CoreAnswer{} : CoreAnswer{200, live()};
    }
    // Whether saves i and j are one request repeated.
    bool repeats(qsizetype i, qsizetype j) const { return api::encode(saves[i]) == api::encode(saves[j]); }
    void write(const QString &next) {
        scene = next;
        hash = "h" + QString::number(hash.mid(1).toInt() + 1);
    }
    QByteArray live() const {
        QJsonObject drawing{{"path", at}, {"hash", hash}, {"scene", scene}};
        if (!images.empty()) drawing["images"] = QJsonObject::fromVariantMap(VaultQueries::toVariantMap(images));
        if (!entries.empty()) drawing["entries"] = QJsonObject::fromVariantMap(VaultQueries::toVariantMap(entries));
        return QJsonDocument(drawing).toJson(QJsonDocument::Compact);
    }
    // The drawing beside a file that stays.
    QByteArray listing() const {
        QJsonArray files{file("other-id", other)};
        if (!at.isEmpty()) files.append(file(id, at));
        const QJsonObject root{{"path", ""},       {"name", "vault"},    {"parent", {}},
                               {"folderNote", {}}, {"format", "FOLDER"}, {"children", files}};
        return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
    }
    static QJsonObject file(const QString &id, const QString &path) {
        return {
            {"kind", "diagram"},      {"path", path},
            {"name", path},           {"parent", ""},
            {"format", "EXCALIDRAW"}, {"version", QJsonObject{{"id", id}, {"hash", "h"}, {"size", 1}, {"modified", 0}}},
            {"links", QJsonArray{}}};
    }
};

// One run of the app with a preview of the drawing open.
struct Run {
    QString error;
    std::unique_ptr<Database> cache, ink;
    QueryClient client;
    WorkspaceStore workspace;
    DrawingStore store;
    Query query;
    // Each scene the preview showed.
    QStringList shown;
    Run(Drawings &drawings, const QString &directory)
        : cache(openInstanceCache(directory, "aa11", &error)), ink(openInkDatabase(directory, "aa11", &error)),
          client(&drawings.http, *cache, 1 << 20, 5), workspace(client),
          store(&drawings.http, client, *ink, workspace, 5) {
        VaultQueries::defineDrawings(client);
        const auto show = [this] {
            const QString scene = preview()["scene"].toString();
            if (shown.isEmpty() || shown.last() != scene) shown << scene;
        };
        QObject::connect(&store, &DrawingStore::savesChanged, show);
        QObject::connect(&query, &Query::dataChanged, show);
        query.setKey({"drawing", path});
        query.setClient(&client);
        check(waitUntil([this] { return query.fetchStatus() == Query::FetchStatus::Idle; }), "the drawing is fetched");
        check(listed(), "the vault is listed");
        shown = {preview()["scene"].toString()};
    }
    bool listed() const {
        return waitUntil([this] { return workspace.syncState() == WorkspaceStore::SyncState::Synced; });
    }
    // Lists the vault again, as when core reports a change.
    void refresh() {
        workspace.refresh();
        check(listed(), "the vault is listed again");
    }
    QVariantMap at(const QString &path) const { return store.saves()[path].toMap(); }
    QVariantMap entry() const { return store.saves()[path].toMap(); }
    QVariantMap preview() const { return entry().contains("scene") ? entry() : query.data().toMap(); }
    State state() const { return State(entry()["state"].toInt()); }
    // Saves an edit of the version shown.
    void save(const QString &scene, const QVariantMap &images = {}) {
        store.save(path, preview()["hash"].toString(), scene, images);
    }
    bool reaches(State state) const {
        return waitUntil([&] { return this->state() == state; });
    }
    // Whether the save reached the query, which then shows it alone.
    bool settles() const {
        return waitUntil([this] { return state() == State::Saved && !entry().contains("scene"); });
    }
};

void saves(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    check(run.state() == State::Idle && run.preview()["scene"] == "old", "an unedited drawing is idle");
    run.save("mine");
    check(run.state() == State::Saving && run.preview()["scene"] == "mine", "a scene shows while it is being saved");
    check(run.settles()
              && run.query.data()
                     == QVariantMap{{"path", path},
                                    {"hash", "h1"},
                                    {"scene", "mine"},
                                    {"images", QVariantMap()},
                                    {"entries", QVariantMap()},
                                    {"pdfPages", QVariantMap()}},
          "a saved scene becomes the query's data");
    check(run.shown == QStringList{"old", "mine"}, "the preview never goes back to the old scene");
    check(drawings.saves.size() == 1 && drawings.saves[0].baseHash == "h0" && drawings.saves[0].scene == "mine"
              && !drawings.saves[0].requestId.isEmpty() && run.entry()["hash"] == "h1",
          "a save names the version edited, and leaves the one to edit next");
    run.store.save(path, "h1", "mine again");
    check(run.settles() && drawings.hash == "h2" && drawings.saves[1].requestId != drawings.saves[0].requestId,
          "the next edit is its own request");
}

void stale(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.write("theirs");
    run.save("mine");
    check(run.reaches(State::Stale) && run.preview()["scene"] == "mine"
              && run.entry()["theirs"] == QVariantMap{{"hash", "h1"}, {"scene", "theirs"}, {"images", QVariantMap()}}
              && drawings.scene == "theirs",
          "a save on an old version keeps both scenes");
    run.store.save(path, run.entry()["theirs"].toMap()["hash"].toString(), run.entry()["scene"].toString());
    check(run.settles() && drawings.scene == "mine" && drawings.saves[1].baseHash == "h1"
              && drawings.saves[1].requestId != drawings.saves[0].requestId,
          "keeping mine replaces their version under a new request");

    drawings.write("theirs again");
    run.save("mine again");
    check(run.reaches(State::Stale) && waitUntil([&] { return run.query.data().toMap()["scene"] == "theirs again"; }),
          "the query follows their version");
    run.store.discard(path);
    check(run.state() == State::Idle && run.preview()["scene"] == "theirs again" && drawings.scene == "theirs again",
          "taking theirs drops mine");
}

void refusals(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {{409, R"({"status":409,"message":"Publication is disabled"})"}};
    run.save("mine");
    check(run.reaches(State::Refused) && run.entry()["error"] == "Publication is disabled" && drawings.saves.size() == 1
              && run.preview()["scene"] == "mine",
          "a refused save says why and keeps the scene");
    run.store.resume();
    run.save("again");
    check(run.settles() && drawings.scene == "again" && drawings.saves.size() == 2,
          "only a new save follows a refusal");
}

void conflicts(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {busy, busy};
    run.save("mine");
    check(run.settles() && drawings.saves.size() == 3 && drawings.repeats(0, 1)
              && drawings.saves[2].requestId != drawings.saves[0].requestId && drawings.scene == "mine",
          "a save core asks for again is repeated once, then made anew");
    drawings.script = {busy, busy, busy};
    run.save("busy");
    check(run.reaches(State::Failed) && drawings.saves.size() == 6 && run.preview()["scene"] == "busy",
          "a drawing that stays busy fails the save and keeps the scene");
}

void retries(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {{}, {}};
    drawings.lost = 1;
    run.save("mine");
    check(run.settles() && drawings.saves.size() == 4 && drawings.repeats(0, 3) && drawings.hash == "h1",
          "dropped connections repeat one request, which is saved once");
    drawings.script = {{}, {}, {}, {}};
    run.save("offline");
    check(run.reaches(State::Failed) && drawings.saves.size() == 8 && !run.entry()["error"].toString().isEmpty()
              && run.preview()["scene"] == "offline",
          "an unreachable core fails the save after three retries and keeps the scene");
    run.store.resume();
    check(run.settles() && drawings.scene == "offline" && drawings.repeats(4, 8), "a reconnect sends it again");

    drawings.during = [&] { run.store.discard(path); };
    run.save("dropped");
    check(waitUntil([&] { return drawings.scene == "dropped"; })
              && !waitUntil([&] { return run.state() != State::Idle; }, 50),
          "the answer to a discarded save is ignored");
}

void laterEdits(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.during = [&] {
        run.save("second");
        run.save("third");
    };
    run.save("first");
    check(run.settles() && drawings.saves.size() == 2 && drawings.saves[1].baseHash == "h1"
              && drawings.scene == "third",
          "the last edit made during a save follows it");
    check(run.shown == QStringList{"old", "first", "second", "third"}, "an earlier save never replaces a later edit");

    drawings.lost = 4;
    run.save("fourth");
    check(run.reaches(State::Failed) && drawings.scene == "fourth", "core can save a scene whose replies are lost");
    run.save("fifth");
    check(run.settles() && drawings.scene == "fifth" && drawings.hash == "h4",
          "a later edit follows the scene core already has");

    drawings.script = {{400, "{}"}};
    drawings.during = [&] { run.save("readable"); };
    run.save("unreadable");
    check(run.settles() && drawings.scene == "readable", "a later edit is sent when the earlier one is refused");

    drawings.during = [&] {
        drawings.write("theirs");
        run.save("seventh");
    };
    run.save("sixth");
    check(run.reaches(State::Stale) && run.preview()["scene"] == "seventh" && drawings.scene == "theirs",
          "a conflict keeps the last edit");
}

void restarts(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        drawings.lost = 4;
        run.save("first");
        check(run.reaches(State::Failed), "the first save fails");
        run.save("second");
    }
    {
        Run run(drawings, directory);
        check(run.state() == State::Failed && run.preview()["scene"] == "second",
              "an unsaved scene survives a restart");
        run.store.resume();
        check(run.settles() && drawings.scene == "second" && drawings.hash == "h2" && drawings.repeats(0, 4),
              "it is sent after the request core has yet to answer");
    }
    Run run(drawings, directory);
    check(run.state() == State::Idle && run.preview()["scene"] == "second", "a saved scene is not kept");
}

void reconnects(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {{}, {}, {}, {}};
    run.save("mine");
    check(waitUntil([&] { return drawings.saves.size() == 3; }), "three attempts fail");
    drawings.during = [&] { run.store.resume(); };
    check(run.settles() && drawings.scene == "mine" && drawings.repeats(0, 4),
          "a reconnect during the last attempt sends the scene again");
}

void refusedLaterEdits(const QString &directory) {
    const CoreAnswer unreadable{404, R"({"status":404,"message":"No readable scene"})"};
    Drawings drawings;
    Run run(drawings, directory);
    drawings.during = [&] {
        run.save("second");
        drawings.during = [&] { drawings.script = {unreadable}; };
    };
    run.save("first");
    check(run.reaches(State::Refused) && drawings.scene == "first" && run.preview()["scene"] == "second",
          "a later edit is refused after core saved the first");
    drawings.script = {unreadable};
    run.save("second");
    check(waitUntil([&] { return drawings.saves.size() == 3; }) && run.reaches(State::Refused), "a retry is refused");
    run.save("third");
    check(run.settles() && drawings.scene == "third" && drawings.hash == "h2",
          "a retry does not conflict with the writer's own save");
}

void images(const QString &directory) {
    const QVariantMap one{{"f1", "N/a.png"}}, two{{"f1", "N/a.png"}, {"f2", "N/b.png"}};
    const QVariantMap three{{"f1", "N/a.png"}, {"f2", "N/b.png"}, {"f3", "c.png"}};
    const std::map<QString, QString> all{{"f1", "N/a.png"}, {"f2", "N/b.png"}, {"f3", "c.png"}};
    Drawings drawings;
    drawings.images = {{"f1", "N/a.png"}};
    {
        Run run(drawings, directory);
        check(run.preview()["images"] == one, "a drawing has its images");
        QObject::connect(&run.store, &DrawingStore::savesChanged, &run.store,
                         [&] { check(run.preview().contains("images"), "every scene shown comes with its images"); });
        run.save("mine", two);
        check(run.preview()["images"] == two, "a new image shows while it is being saved");
        check(run.settles() && drawings.images.size() == 2 && run.preview()["images"] == two,
              "a save tells core which file each image is");
        drawings.script = {{400, "{}"}};
        drawings.during = [&] { run.save("readable", three); };
        run.save("unreadable", two);
        check(run.settles() && drawings.images == all, "an edit after a refused one keeps its images");
        drawings.lost = 4;
        run.save("again", two);
        check(run.reaches(State::Failed), "core's replies are lost");
        run.save("offline", three);
        check(run.reaches(State::Saving) && run.preview()["images"] == three, "a later edit adds another");
    }
    Run run(drawings, directory);
    check(run.preview()["scene"] == "offline" && run.preview()["images"] == three, "a restart keeps it");
    run.store.resume();
    check(run.settles() && drawings.images == all, "and core gets it");
    drawings.write("theirs");
    drawings.images = {{"f4", "d.png"}};
    run.save("mine", three);
    check(run.reaches(State::Stale) && run.preview()["images"] == three
              && run.entry()["theirs"].toMap()["images"] == QVariantMap{{"f4", "d.png"}},
          "a conflict keeps the images of both");
}

void movesImages(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {{}, {}, {}, {}};
    run.save("mine", {{"f1", drawings.other}, {"f2", "Gone.png"}});
    check(run.reaches(State::Failed), "an edit with images waits for core");
    drawings.other = "Moved.png";
    run.refresh();
    run.store.resume();
    check(run.settles() && drawings.images == std::map<QString, QString>{{"f1", "Moved.png"}, {"f2", "Gone.png"}},
          "it names each image file where it is now, and one that is gone where it was");
}

// The saved listing still has the old path when the next run starts.
void renames(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        drawings.script = {{}, {}, {}, {}};
        run.save("offline");
        check(run.reaches(State::Failed), "an edit made offline waits");
    }
    drawings.at = renamed;
    Run run(drawings, directory);
    check(run.at(renamed)["scene"] == "offline" && run.at(path).isEmpty(), "an unsaved scene shows at the new path");
    check(waitUntil([&] { return drawings.scene == "offline"; }, 1000), "it is sent to the new path");
}

void renamesDuringRun(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.at = renamed;
    run.save("mine");
    check(run.reaches(State::Refused), "core refuses the old path before the listing is known");
    run.refresh();
    const auto saved = [&](const QString &scene) {
        return waitUntil(
            [&] {
                return drawings.scene == scene && run.at(renamed)["state"] == int(State::Saved)
                       && !run.at(renamed).contains("scene");
            },
            1000);
    };
    check(saved("mine") && run.at(path).isEmpty(), "a rename sends the scene to the new path");
    run.store.save(path, "h1", "open meanwhile");
    check(saved("open meanwhile") && run.at(path).isEmpty(), "an edit begun at the old path follows the file");

    // The listing overtakes the answer from the old path.
    drawings.at = path;
    drawings.during = [&] { run.refresh(); };
    run.store.save(renamed, "h2", "overtaken");
    check(waitUntil([&] { return drawings.scene == "overtaken" && run.settles(); }, 1000) && run.at(renamed).isEmpty(),
          "a request sent to the old path is sent again");

    // Renamed once core has the scene, before the query does.
    QObject::connect(&run.store, &DrawingStore::savesChanged, &run.store, [&] {
        if (drawings.at == renamed || run.state() != State::Saved) return;
        drawings.at = renamed;
        run.workspace.refresh();
    });
    run.store.save(path, "h3", "just saved");
    check(saved("just saved"), "a rename straight after a save ends at the new path");
}

void deletions(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        drawings.at.clear();
        run.save("mine");
        check(run.reaches(State::Refused), "a deleted drawing is refused");
        run.refresh();
        check(run.state() == State::Refused && run.preview()["scene"] == "mine", "its unsaved scene is kept");
    }
    {
        Run run(drawings, directory);
        run.store.resume();
        check(run.ink->query("SELECT 1 FROM drawing")->size() == 1, "a restart keeps it too");
    }
    drawings.at = renamed;
    Run run(drawings, directory);
    check(waitUntil([&] { return drawings.scene == "mine"; }, 1000), "it is sent once the vault lists its file");
}

void recreations(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {{}, {}, {}, {}};
    run.save("mine");
    check(run.reaches(State::Failed), "an unsaved scene waits");
    drawings.id = "new-id";
    run.refresh();
    check(waitUntil([&] { return drawings.scene == "mine"; }, 1000), "a drawing made again takes the unsaved scene");
}

const QVariantList gone{QVariantMap{{"id", "drawing-id"}, {"path", path}, {"error", ""}}};

void replacements(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    drawings.script = {{}, {}, {}, {}};
    run.save("mine");
    check(run.reaches(State::Failed), "an unsaved scene waits");
    drawings.at.clear();
    run.refresh();
    drawings.other = path;
    run.refresh();
    check(run.entry().isEmpty(), "another drawing moved to that path does not take it");
    check(run.ink->query("SELECT 1 FROM drawing")->size() == 1, "and it is kept");
    check(run.store.deleted() == gone, "it is still named");
    run.store.restore("drawing-id");
    const QString beside = "N/A b 1.excalidraw.md";
    check(waitUntil([&] { return drawings.at == beside; }) && drawings.scene == "mine",
          "it is restored beside the other");
}

// Leaves an unsaved scene of a drawing that is then deleted.
void loseFile(Drawings &drawings, Run &run, const QVariantMap &images = {}) {
    drawings.script = {{}, {}, {}, {}};
    run.save("mine", images);
    check(run.reaches(State::Failed) && run.store.deleted().isEmpty(), "an unsaved scene of a listed file waits");
    drawings.at.clear();
    run.refresh();
}

void keepsDeleted(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        loseFile(drawings, run);
        check(run.store.deleted() == gone, "a deleted drawing with an unsaved scene is named");
    }
    {
        Run run(drawings, directory);
        check(run.store.deleted() == gone, "a restart still names it");
        drawings.script = {{409, R"({"status":409,"message":"Publication is disabled"})"}};
        run.store.restore("drawing-id");
        check(run.store.deleted().isEmpty(), "it is not named while it is being restored");
        check(waitUntil([&] { return !run.store.deleted().isEmpty(); })
                  && run.store.deleted()[0].toMap()["error"] == "Publication is disabled",
              "a refusal says why");
        drawings.lost = 1;
        drawings.during = [&] { drawings.during = [&] { run.refresh(); }; };
        run.store.restore("drawing-id");
        check(waitUntil([&] { return run.settles() || run.entry().isEmpty(); }) && drawings.scene == "mine"
                  && drawings.at == path && run.store.deleted().isEmpty(),
              "restoring creates the file, once");
        run.refresh();
        check(waitUntil([&] { return run.ink->query("SELECT 1 FROM drawing")->isEmpty(); }) && drawings.hash == "h1",
              "nothing is left unsaved");
        check(waitUntil([&] { return run.query.data().toMap()["scene"] == "mine"; }), "the preview shows the new file");
        run.save("later");
        check(waitUntil([&] { return drawings.scene == "later"; }), "the new file takes edits");
    }
}

void restoresImages(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    loseFile(drawings, run, {{"f1", drawings.other}, {"f2", "Gone.png"}});
    drawings.other = "Moved.png";
    run.refresh();
    run.store.restore("drawing-id");
    check(waitUntil([&] { return drawings.at == path; }), "a drawing that lost an image file is restored");
    check(drawings.images == std::map<QString, QString>{{"f1", "Moved.png"}},
          "with each image file that is left, where it is now");
}

void restoresEntries(const QString &directory) {
    const std::map<QString, QString> old{{"e1", "$$y$$"}, {"p1", "[[Book.pdf#page=2]]"}};
    const std::map<QString, QString> latest{{"e1", "$$x$$"}, {"u1", "https://x.org/y.png"}};
    std::map<QString, QString> all = old;
    for (const auto &[fileId, entry] : latest)
        all[fileId] = entry;
    Drawings drawings;
    drawings.entries = old;
    {
        Run run(drawings, directory);
        run.save("first");
        check(run.settles(), "a drawing with an equation is saved");
        drawings.write("theirs");
        drawings.entries = latest;
        drawings.script = {{}, {}, {}, {}};
        run.save("mine");
        check(run.reaches(State::Failed), "an edit waits for core");
        run.client.invalidate({"drawing"});
        check(waitUntil([&] { return run.query.data().toMap()["scene"] == "theirs"; }),
              "the desktop changed the drawing");
        run.store.resume();
        check(run.reaches(State::Stale), "which is a conflict");
        drawings.script = {{}, {}, {}, {}};
        run.store.save(path, drawings.hash, "mine");
        check(run.reaches(State::Failed), "the writer keeps the tablet's scene");
        drawings.at.clear();
        run.refresh();
        check(run.store.deleted() == gone, "but the drawing is deleted");
    }
    Run run(drawings, directory);
    run.store.restore("drawing-id");
    check(waitUntil([&] { return drawings.at == path; }) && drawings.scene == "mine", "it is restored after a restart");
    check(drawings.entries == all, "with every entry seen, each as last seen");
}

// The conflict's answer is the last sight of the note.
void restoresTheirEntries(const QString &directory) {
    Drawings drawings;
    drawings.entries = {{"e1", "$$x$$"}, {"e2", "$$z$$"}};
    Run run(drawings, directory);
    run.save("first");
    check(run.settles(), "a drawing with equations is saved");
    const std::map<QString, QString> latest{{"e1", "$$y$$"}};
    drawings.write("theirs");
    drawings.entries = latest;
    run.save("mine");
    check(run.reaches(State::Stale), "the desktop edited an equation first");
    drawings.at.clear();
    run.refresh();
    run.store.restore("drawing-id");
    check(waitUntil([&] { return drawings.at == path; }) && drawings.scene == "mine", "the tablet's scene is restored");
    check(drawings.entries == std::map<QString, QString>{{"e1", "$$y$$"}, {"e2", "$$z$$"}},
          "with the edited equation and the one that only the tablet's scene may show");
}

// A draft kept before paths were.
void upgrades(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        drawings.script = {{}, {}, {}, {}};
        run.save("mine");
        check(run.reaches(State::Failed) && run.ink->exec("UPDATE drawing SET path = NULL"), "an old draft waits");
    }
    { const Run run(drawings, directory); }
    drawings.at.clear();
    { const Run run(drawings, directory); }
    Run run(drawings, directory);
    check(run.store.deleted() == gone, "its path is known once a listing has it");
}

// Two drawings deleted at one path, each with an unsaved scene.
void twins(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        loseFile(drawings, run);
        check(run.ink->exec("INSERT INTO drawing(file_id, request, path) VALUES(?, ?, ?)",
                            {"a-id", api::encode(api::DrawingSave{"r", "h", "twin"}), path}),
              "an earlier drawing was deleted there too");
    }
    Run run(drawings, directory);
    const QVariantList twin{QVariantMap{{"id", "a-id"}, {"path", path}, {"error", ""}}};
    run.store.restore("drawing-id");
    check(waitUntil([&] { return drawings.at == path; }), "one is restored");
    run.refresh();
    check(run.store.deleted() == twin && run.entry()["scene"].toString() != "twin", "the other stays apart from it");
    drawings.at.clear();
    run.store.restore("a-id");
    check(waitUntil([&] { return drawings.at == "N/A b 1.excalidraw.md"; }) && drawings.scene == "twin",
          "it gets its own file");
}

void twinsAtOnce(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    loseFile(drawings, run);
    run.ink->exec("INSERT INTO drawing(file_id, request, path) VALUES(?, ?, ?)",
                  {"a-id", api::encode(api::DrawingSave{"r", "h", "twin"}), "N/A b.Excalidraw.md"});
    run.ink->exec("INSERT INTO drawing(file_id, request, path) VALUES(?, ?, ?)",
                  {"b-id", api::encode(api::DrawingSave{"r", "h", "twin"}), "N/A b.Excalidraw.md"});
    Run next(drawings, directory);
    next.store.restore("a-id");
    next.store.restore("b-id");
    const auto asked = [&](const QByteArray &name) {
        return std::any_of(drawings.core.requests.begin(), drawings.core.requests.end(), [&](const CoreRequest &each) {
            return each.method == "POST" && QByteArray::fromPercentEncoding(each.path) == "/v1/drawings/" + name;
        });
    };
    check(waitUntil([&] { return asked("N/A b.Excalidraw.md") && asked("N/A b 1.Excalidraw.md"); }),
          "two restored before a listing get two files");
}

void restoresAfterAnotherLeft(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    loseFile(drawings, run);
    drawings.at = path;
    drawings.id = "new-id";
    drawings.write("theirs");
    run.store.restore("drawing-id");
    check(run.reaches(State::Stale), "another file is in the way");
    drawings.at.clear();
    check(run.store.deleted().size() == 1, "the drawing is still named");
    run.store.restore("drawing-id");
    check(waitUntil([&] { return drawings.at == path && drawings.scene == "mine"; }), "a second try restores it");
}

void discardsDeleted(const QString &directory) {
    Drawings drawings;
    {
        Run run(drawings, directory);
        loseFile(drawings, run);
    }
    Run run(drawings, directory);
    run.store.drop("drawing-id");
    check(run.store.deleted().isEmpty() && run.ink->query("SELECT 1 FROM drawing")->isEmpty() && drawings.at.isEmpty(),
          "a deleted drawing's scene can be dropped after a restart");
}

void restoresOverAnother(const QString &directory) {
    Drawings drawings;
    Run run(drawings, directory);
    loseFile(drawings, run);
    // Made again by another program, not yet listed.
    drawings.at = path;
    drawings.id = "new-id";
    drawings.write("theirs");
    run.store.restore("drawing-id");
    check(run.reaches(State::Stale) && drawings.scene == "theirs", "a restored drawing never replaces a new file");
    check(run.store.deleted()[0].toMap()["error"] == "Another file was made there.", "the reason is given");
    const auto sent = drawings.saves.size();
    run.refresh();
    check(waitUntil([&] { return drawings.saves.size() > sent && run.state() == State::Stale; })
              && run.preview()["scene"] == "mine" && drawings.scene == "theirs",
          "its unsaved scene stays with the new file");
    check(run.store.deleted().isEmpty(), "and the notice ends");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QTemporaryDir directory;
    saves(directory.filePath("saves"));
    stale(directory.filePath("stale"));
    refusals(directory.filePath("refusals"));
    conflicts(directory.filePath("conflicts"));
    retries(directory.filePath("retries"));
    laterEdits(directory.filePath("later-edits"));
    restarts(directory.filePath("restarts"));
    reconnects(directory.filePath("reconnects"));
    refusedLaterEdits(directory.filePath("refused-later-edits"));
    images(directory.filePath("images"));
    movesImages(directory.filePath("moves-images"));
    renames(directory.filePath("renames"));
    renamesDuringRun(directory.filePath("renames-during-run"));
    deletions(directory.filePath("deletions"));
    recreations(directory.filePath("recreations"));
    replacements(directory.filePath("replacements"));
    keepsDeleted(directory.filePath("keeps-deleted"));
    restoresImages(directory.filePath("restores-images"));
    restoresEntries(directory.filePath("restores-entries"));
    restoresTheirEntries(directory.filePath("restores-their-entries"));
    upgrades(directory.filePath("upgrades"));
    twins(directory.filePath("twins"));
    twinsAtOnce(directory.filePath("twins-at-once"));
    restoresAfterAnotherLeft(directory.filePath("another-left"));
    discardsDeleted(directory.filePath("discards-deleted"));
    restoresOverAnother(directory.filePath("restores-over-another"));
    if (failures) return 1;
    qInfo() << "PASS: an edited scene shows until core has it, is never lost to a conflict, a lost reply, a later"
               " edit or a restart, and never replaces a version the writer has not seen";
    return 0;
}

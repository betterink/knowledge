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
            check(named == "/v1/drawings/" + path.toUtf8() || named == "/v1/drawings/" + renamed.toUtf8(),
                  "a request names its drawing");
            if (at.isEmpty() || named != "/v1/drawings/" + at.toUtf8()) {
                if (during) std::exchange(during, {})();
                return CoreAnswer{404, R"({"status":404,"message":"No such file"})"};
            }
            return request.method == "GET" ? CoreAnswer{200, live()} : answer(request.body);
        };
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
                     == QVariantMap{{"path", path}, {"hash", "h1"}, {"scene", "mine"}, {"images", QVariantMap()}},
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
    renames(directory.filePath("renames"));
    renamesDuringRun(directory.filePath("renames-during-run"));
    deletions(directory.filePath("deletions"));
    recreations(directory.filePath("recreations"));
    replacements(directory.filePath("replacements"));
    if (failures) return 1;
    qInfo() << "PASS: an edited scene shows until core has it, is never lost to a conflict, a lost reply, a later"
               " edit or a restart, and never replaces a version the writer has not seen";
    return 0;
}

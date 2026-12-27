#include "DrawingStore.h"
#include "FakeCore.h"
#include "InstanceCache.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <memory>

namespace {

using State = DrawingStore::State;

const QString path = "N/A b.excalidraw.md";

// Holds one drawing as core does. Scripted answers go first and save nothing.
struct Drawings {
    FakeCore core;
    HttpClient http{core.url()};
    QString hash = "h0", scene = "old";
    QList<CoreAnswer> script;
    QList<api::DrawingSave> saves;
    Drawings() {
        core.answer = [this](const CoreRequest &request) {
            check(request.path == "/v1/drawings/N/A%20b.excalidraw.md", "a request names its drawing");
            return request.method == "GET" ? CoreAnswer{200, live()} : answer(request.body);
        };
    }
    CoreAnswer answer(const QByteArray &body) {
        saves << api::parse<api::DrawingSave>(body).value_or(api::DrawingSave{});
        const api::DrawingSave &save = saves.last();
        if (!script.isEmpty()) return script.takeFirst();
        if (save.scene != scene && save.baseHash != hash) return {412, live()};
        if (save.scene != scene) write(save.scene);
        return {200, live()};
    }
    void write(const QString &next) {
        scene = next;
        hash = "h" + QString::number(hash.mid(1).toInt() + 1);
    }
    QByteArray live() const {
        return QJsonDocument(QJsonObject{{"path", path}, {"hash", hash}, {"scene", scene}})
            .toJson(QJsonDocument::Compact);
    }
};

// One run of the app with a preview of the drawing open.
struct Run {
    QString error;
    std::unique_ptr<Database> cache;
    QueryClient client;
    DrawingStore store;
    Query query;
    // Each scene the preview showed.
    QStringList shown;
    Run(Drawings &drawings, const QString &directory)
        : cache(openInstanceCache(directory, "aa11", &error)), client(&drawings.http, *cache, 1 << 20, 5),
          store(&drawings.http, client) {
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
        shown = {preview()["scene"].toString()};
    }
    QVariantMap entry() const { return store.saves()[path].toMap(); }
    QVariantMap preview() const { return entry().contains("scene") ? entry() : query.data().toMap(); }
    State state() const { return State(entry()["state"].toInt()); }
    // Saves an edit of the version shown.
    void save(const QString &scene) { store.save(path, preview()["hash"].toString(), scene); }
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
    check(run.settles() && run.query.data() == QVariantMap{{"path", path}, {"hash", "h1"}, {"scene", "mine"}},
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
              && run.entry()["theirs"] == QVariantMap{{"hash", "h1"}, {"scene", "theirs"}}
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
    run.save("again");
    check(run.settles() && drawings.scene == "again", "a new save follows a refusal");

    drawings.script = {{}};
    run.save("lost");
    check(run.reaches(State::Failed) && !run.entry()["error"].toString().isEmpty() && run.preview()["scene"] == "lost",
          "a dropped connection fails the save and keeps the scene");
    run.save("lost");
    check(run.settles() && drawings.scene == "lost" && drawings.saves[2].requestId == drawings.saves[3].requestId,
          "saving a failed scene again repeats its request");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QTemporaryDir directory;
    saves(directory.filePath("saves"));
    stale(directory.filePath("stale"));
    refusals(directory.filePath("refusals"));
    if (failures) return 1;
    qInfo() << "PASS: an edited scene shows until core has it, is kept when core does not take it, and never"
               " replaces a version the writer has not seen";
    return 0;
}

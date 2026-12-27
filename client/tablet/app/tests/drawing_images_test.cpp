#include "FakeCore.h"
#include "InkDatabase.h"
#include "InstanceCache.h"
#include "PageDrawings.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QTemporaryDir>

namespace {

const QString planPath = "Plan.excalidraw.md";

QJsonObject image(const QString &fileId, qreal x) {
    return {{"id", "Image" + fileId}, {"type", "image"}, {"x", x},          {"y", 0},
            {"width", 100},           {"height", 100},   {"fileId", fileId}};
}

QString sceneOf(const QJsonArray &elements) {
    return QJsonDocument(QJsonObject{{"elements", elements}}).toJson(QJsonDocument::Compact);
}

// A vault with one drawing: a red and a blue image side by side.
struct Vault {
    FakeCore core;
    HttpClient http{core.url()};
    int hash = 0;
    QString scene = sceneOf({image("red", 0), image("blue", 100)});
    QJsonObject images{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}};
    // What core was asked to save.
    QList<api::DrawingSave> saves;
    Vault() {
        core.answer = [this](const CoreRequest &request) {
            if (request.path == "/v1/workspace") return CoreAnswer{200, listing()};
            if (request.body.isEmpty()) return CoreAnswer{200, drawing()};
            saves << api::parse<api::DrawingSave>(request.body).value_or(api::DrawingSave{});
            if (saves.last().baseHash != "h" + QString::number(hash)) return CoreAnswer{412, drawing()};
            scene = saves.last().scene;
            ++hash;
            return CoreAnswer{200, drawing()};
        };
    }
    QByteArray drawing() const {
        return QJsonDocument(
                   QJsonObject{
                       {"path", planPath}, {"hash", QString("h%1").arg(hash)}, {"scene", scene}, {"images", images}})
            .toJson(QJsonDocument::Compact);
    }
    static QByteArray listing() {
        const QJsonObject version{{"id", "plan-id"}, {"hash", ""}, {"size", 1}, {"modified", 1}};
        const QJsonObject plan{{"kind", "diagram"},      {"path", planPath},      {"name", planPath},  {"parent", ""},
                               {"format", "EXCALIDRAW"}, {"links", QJsonArray()}, {"version", version}};
        const QJsonObject root{{"path", ""},       {"name", "vault"},    {"parent", {}},
                               {"folderNote", {}}, {"format", "FOLDER"}, {"children", QJsonArray{plan}}};
        return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
    }
};

// The app's stores with the drawing shown.
struct Page {
    QString error;
    std::unique_ptr<Database> cache, ink;
    QueryClient client;
    WorkspaceStore workspace;
    DrawingStore saves;
    PageDrawings drawings;
    Page(Vault &vault, const QString &directory)
        : cache(openInstanceCache(directory, "aa11", &error)), ink(openInkDatabase(directory, "aa11", &error)),
          client(&vault.http, *cache, 1 << 20, 5), workspace(client), saves(&vault.http, client, *ink, workspace, 5) {
        VaultQueries::defineDrawings(client);
        drawings.setProperty("client", QVariant::fromValue(&client));
        drawings.setProperty("saves", QVariant::fromValue(&saves));
        check(waitUntil([this] {
                  return plan()->status() == PageDrawing::Status::Shown
                         && workspace.syncState() == WorkspaceStore::SyncState::Synced;
              }),
              "the drawing is shown");
    }
    PageDrawing *plan() { return drawings.at(planPath); }
    void deleteAt(QPointF at) {
        plan()->store()->select(at, 1);
        plan()->store()->deleteSelection();
    }
    // Whether the last save core was sent, of so many, has ended this way.
    bool ends(const Vault &vault, qsizetype count, DrawingStore::State state) {
        return waitUntil([&] {
            return vault.saves.size() == count && plan()->saved() == state
                   && !saves.saves()[planPath].toMap().contains("scene") == (state == DrawingStore::State::Saved);
        });
    }
};

void naming(const QString &directory) {
    using State = DrawingStore::State;
    using Images = std::map<QString, QString>;
    Vault vault;
    Page page(vault, directory);
    const Images both{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}};
    page.deleteAt({50, 50});
    vault.images.remove("red");
    check(page.ends(vault, 1, State::Saved) && vault.saves[0].images == both, "a save names the image it deletes");
    page.plan()->store()->undo();
    check(page.ends(vault, 2, State::Saved) && vault.saves[1].images == both, "undoing that names its file again");

    // Another program replaces every image.
    vault.scene = sceneOf({image("green", 0)});
    vault.images = {{"green", "Green.png"}};
    ++vault.hash;
    page.deleteAt({50, 50});
    check(page.ends(vault, 3, State::Stale), "a save of the older version conflicts");
    page.plan()->keepMine();
    check(page.ends(vault, 4, State::Saved)
              && vault.saves[3].images
                     == Images{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}, {"green", "Green.png"}},
          "keeping mine names theirs too, for core to drop");

    vault.scene = sceneOf({image("white", 0)});
    vault.images = {{"white", "White.png"}};
    ++vault.hash;
    page.client.invalidate({"drawing", planPath});
    check(waitUntil([&] { return page.plan()->scene().visible().first().fileId() == "white"; }),
          "another program's scene is shown");
    page.deleteAt({50, 50});
    check(page.ends(vault, 5, State::Saved) && vault.saves[4].images == Images{{"white", "White.png"}},
          "and later saves name its images only");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    const QTemporaryDir directory;
    naming(directory.path());
    return failures ? 1 : 0;
}

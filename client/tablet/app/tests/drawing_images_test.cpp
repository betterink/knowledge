#include "FakeCore.h"
#include "InkDatabase.h"
#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InstanceCache.h"
#include "MediaProvider.h"
#include "PageDrawings.h"
#include "DrawingPictures.h"
#include "SceneView.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "VaultMedia.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QBuffer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QTemporaryDir>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickWindow>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

namespace {

const QString planPath = "Plan.excalidraw.md";
const QByteArray redRequest = "/v1/files/Media/Red%20square.png";
const QColor grey("#e7e7e7");

QByteArray png(const QColor &color, const QSize &size = {40, 40}) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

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
    QHash<QByteArray, QByteArray> files{{redRequest, png(Qt::red)}, {"/v1/files/Blue.png", png(Qt::blue)}};
    int modified = 1;
    QStringList pictures{"Media/Red square.png", "Blue.png", "Gone.png"};
    QJsonObject pdfPages, entries;
    // The request that gets no answer.
    QByteArray down;
    // What core was asked to save.
    QList<api::DrawingSave> saves;
    Vault() {
        core.answer = [this](const CoreRequest &request) {
            if (request.path == "/v1/workspace") return CoreAnswer{200, listing()};
            if (request.path == down) return CoreAnswer{};
            if (!request.path.startsWith("/v1/drawings/"))
                return files.contains(request.path) ? CoreAnswer{200, files[request.path]} : CoreAnswer{404, "{}"};
            if (request.body.isEmpty()) return CoreAnswer{200, drawing()};
            saves << api::parse<api::DrawingSave>(request.body).value_or(api::DrawingSave{});
            if (saves.last().baseHash != "h" + QString::number(hash)) return CoreAnswer{412, drawing()};
            scene = saves.last().scene;
            ++hash;
            return CoreAnswer{200, drawing()};
        };
    }
    QByteArray drawing() const {
        return QJsonDocument(QJsonObject{{"path", planPath},
                                         {"hash", QString("h%1").arg(hash)},
                                         {"scene", scene},
                                         {"images", images},
                                         {"entries", entries},
                                         {"pdfPages", pdfPages}})
            .toJson(QJsonDocument::Compact);
    }
    QByteArray listing() const {
        QJsonObject plan = file(planPath, "diagram", "EXCALIDRAW");
        plan["links"] = QJsonArray();
        QJsonArray children{plan};
        for (const QString &path : pictures) {
            QJsonObject picture = file(path, "attachment", path.endsWith(".pdf") ? "PDF" : "IMAGE_PNG");
            picture["metadata"] = QJsonObject{{"kind", "unreadable"}};
            children.append(picture);
        }
        const QJsonObject root{{"path", ""},       {"name", "vault"},    {"parent", {}},
                               {"folderNote", {}}, {"format", "FOLDER"}, {"children", children}};
        return QJsonDocument(QJsonObject{{"name", "vault"}, {"root", root}}).toJson(QJsonDocument::Compact);
    }
    QJsonObject file(const QString &path, const QString &kind, const QString &format) const {
        // Blue.png is the newest.
        const QJsonObject version{
            {"id", "id-" + path.left(3)}, {"hash", ""}, {"size", 1}, {"modified", modified + int(path == "Blue.png")}};
        return {{"kind", kind}, {"path", path},     {"name", path},
                {"parent", ""}, {"format", format}, {"version", version}};
    }
    qsizetype asked(const QByteArray &path) const {
        return std::count_if(core.requests.begin(), core.requests.end(),
                             [&](const CoreRequest &request) { return request.path == path; });
    }
};

// The app's stores and one embed of the drawing.
struct Page {
    QString error;
    std::unique_ptr<Database> cache, ink;
    QueryClient client;
    WorkspaceStore workspace;
    DrawingStore saves;
    PageDrawings drawings;
    QQmlEngine engine;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> block;
    Page(Vault &vault, const QString &directory)
        : cache(openInstanceCache(directory, "aa11", &error)), ink(openInkDatabase(directory, "aa11", &error)),
          client(&vault.http, *cache, 1 << 20, 5), workspace(client), saves(&vault.http, client, *ink, workspace, 5) {
        VaultQueries::defineDrawings(client);
        drawings.setProperty("client", QVariant::fromValue(&client));
        drawings.setProperty("saves", QVariant::fromValue(&saves));
        drawings.setProperty("workspace", QVariant::fromValue(&workspace));
        engine.addImageProvider(VaultMedia::provider, VaultMedia::create(&vault.http, workspace, directory + "/media"));
        window.resize(400, 200);
        window.show();
        show();
        check(waitUntil([this] {
                  return plan()->status() == PageDrawing::Status::Shown
                         && workspace.syncState() == WorkspaceStore::SyncState::Synced;
              }),
              "the drawing is shown");
    }
    PageDrawing *plan() { return drawings.at(planPath); }
    void show() {
        QQmlComponent component(&engine);
        component.loadFromModule("KnowledgeApp", "DrawingBlock");
        block.reset(
            qobject_cast<QQuickItem *>(component.createWithInitialProperties({{"drawing", QVariant::fromValue(plan())},
                                                                              {"size", ""},
                                                                              {"view", {}},
                                                                              {"tappable", false},
                                                                              {"selected", false},
                                                                              {"width", 400}})));
        if (!block) qFatal("%s", qPrintable(component.errorString()));
        block->setParentItem(window.contentItem());
    }
    // Whether the image that starts at x has this colour in its middle.
    bool shows(qreal x, const QColor &color, int ms = 5000) {
        return waitUntil(
            [&] {
                const auto *view = block->findChild<excalidraw::SceneView *>();
                const QPointF middle = view->mapToScene(view->toItem().map(QPointF(x + 50, 50)));
                return window.grabWindow().pixelColor(middle.toPoint()) == color;
            },
            ms);
    }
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

void showing(const QString &directory) {
    Vault vault;
    vault.scene = sceneOf({image("red", 0), image("blue", 100), image("gone", 200)});
    vault.images["gone"] = "Gone.png";
    Page page(vault, directory);
    check(page.shows(0, grey, 0), "an image is grey until its file is here");
    check(page.shows(0, Qt::red) && page.shows(100, Qt::blue), "each image shows its own file");
    check(waitUntil([&] { return vault.asked("/v1/files/Gone.png") == 1; }) && page.shows(200, grey),
          "an image whose file core cannot find stays grey");
    page.block.reset();
    page.show();
    check(page.shows(0, Qt::red) && vault.asked(redRequest) == 1, "a file is fetched once");

    vault.files[redRequest] = png(Qt::green);
    ++vault.modified;
    page.workspace.refresh();
    check(page.shows(0, Qt::green) && page.shows(100, Qt::blue), "an edited file shows as it is now");
    vault.images["gone"] = "Media/Red square.png";
    ++vault.hash;
    page.client.invalidate({"drawing", planPath});
    check(page.shows(200, Qt::green), "an image that another program gave a new file shows it");
    vault.pictures.removeOne("Blue.png");
    page.workspace.refresh();
    check(page.shows(100, grey) && page.shows(0, Qt::green), "a deleted file no longer shows");
}

void reconnecting(const QString &directory) {
    Vault vault;
    vault.scene = sceneOf({image("red", 0), image("gone", 100)});
    vault.images["gone"] = "Gone.png";
    vault.down = redRequest;
    Page page(vault, directory);
    const auto *media = static_cast<MediaProvider *>(page.engine.imageProvider(VaultMedia::provider));
    // Qt resends a request itself before it fails.
    check(waitUntil([&] { return media->failureOf("1/id-Med") == MediaFailure::Offline; }), "core cannot be reached");
    vault.down.clear();
    check(page.shows(0, Qt::red, 8000), "an image shows once core can be reached again");
    check(vault.asked("/v1/files/Gone.png") == 1, "a file core does not have is not asked for again");
}

void loading(const QString &directory) {
    Vault vault;
    vault.files["/v1/files/Blue.png"] = png(Qt::blue, {2000, 1000});
    Page page(vault, directory);
    QQmlComponent component(&page.engine);
    component.setData("import KnowledgeApp\nDrawingPictures { images: ({}) }", {});
    const std::unique_ptr<QObject> object(component.create());
    const auto &loader = *qobject_cast<DrawingPictures *>(object.get());
    const auto url = [&](const QString &path) { return page.workspace.file(path)["picture"]; };
    check(waitUntil([&] { return url("Blue.png").isValid(); }), "the vault is listed");
    object->setProperty("images", QVariantMap{{"red", url("Media/Red square.png")}});
    object->setProperty("images", QVariantMap{{"blue", url("Blue.png")}});
    check(waitUntil([&] { return loader.pictures().files.contains("blue"); })
              && loader.pictures().files["blue"].size() == QSize(1024, 512),
          "a large picture is held no larger than a page shows it");
    check(!waitUntil([&] { return loader.pictures().files.contains("red"); }, 300),
          "an image that left while it loaded is not held");
}

void adding(const QString &directory) {
    Vault vault;
    vault.pictures << "Odd [1].png";
    Page page(vault, directory);
    QStringList listed;
    for (const QVariant &file : page.workspace.images())
        listed << file.toMap()["path"].toString();
    check(listed == QStringList{"Blue.png", "Gone.png", "Media/Red square.png"},
          "the images that a link can name are listed, newest first");

    page.plan()->addImage(page.workspace.file("Blue.png"), {50, 200}, {40, 40});
    page.plan()->addImage(page.workspace.file("Gone.png"), {150, 200}, {40, 40});
    const auto visible = page.plan()->scene().visible();
    check(visible[2].fileId() == "blue" && visible[3].fileId() == "idGon",
          "an image of a file in the drawing shares its file ID, and another gets its own");
    check(waitUntil([&] { return vault.scene == excalidraw::toJson(page.plan()->scene()); })
              && vault.saves.last().images
                     == std::map<QString, QString>{{"red", "Media/Red square.png"},
                                                   {"blue", "Blue.png"},
                                                   {"idGon", "Gone.png"}},
          "core is told the file of a new image");
}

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
    check(page.shows(0, Qt::red), "and shows its picture");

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

void duplicating(const QString &directory) {
    Vault vault;
    Page page(vault, directory);
    const auto isSaved = [&] {
        return waitUntil([&] { return vault.scene == excalidraw::toJson(page.plan()->scene()); })
               && vault.saves.last().images
                      == std::map<QString, QString>{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}};
    };
    page.plan()->store()->select({50, 50}, 1);
    page.plan()->store()->duplicateSelection();
    page.plan()->store()->moveSelection(190, 0);
    check(isSaved() && page.plan()->scene().visible().size() == 3, "a copied image adds no file to the save");
    check(page.shows(200, Qt::red) && vault.asked(redRequest) == 1, "it shows the picture that was fetched once");
    page.deleteAt({50, 50});
    check(isSaved() && page.shows(200, Qt::red), "and keeps it when the first is deleted");
}

void pasting(const QString &directory) {
    using State = DrawingStore::State;
    Vault vault;
    Page page(vault, directory);
    page.plan()->store()->select({50, 50}, 1);
    const excalidraw::Scene copied = page.plan()->store()->copySelection();
    page.plan()->store()->deleteSelection();
    vault.images.remove("red");
    check(page.ends(vault, 1, State::Saved), "the copied image is deleted from the vault's file");
    page.plan()->store()->pasteScene(copied, {250, 50});
    check(page.ends(vault, 2, State::Saved)
              && vault.saves.last().images
                     == std::map<QString, QString>{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}},
          "a save names the file of an image that is pasted after that");
    check(page.shows(200, Qt::red) && vault.asked(redRequest) == 1, "which shows the picture that was fetched once");

    vault.scene = sceneOf({image("blue", 100)});
    vault.images.remove("red");
    ++vault.hash;
    page.client.invalidate({"drawing", planPath});
    check(waitUntil([&] { return page.plan()->scene().visible().size() == 1; }), "another program removes it");
    page.plan()->store()->pasteScene(copied, {250, 50});
    check(page.ends(vault, 3, State::Saved)
              && vault.saves.last().images
                     == std::map<QString, QString>{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}},
          "pasted into that program's drawing it still names its file");
    check(page.shows(200, Qt::red), "and shows its picture");
}

void inserting(const QString &directory) {
    using State = DrawingStore::State;
    using Images = std::map<QString, QString>;
    Vault vault;
    vault.pictures << "Green.png" << "Odd [1].png";
    vault.files["/v1/files/Green.png"] = png(Qt::green);
    Page page(vault, directory);
    // As a library holds it.
    const auto insert = [&](const QString &fileId, const QString &path) {
        QJsonObject item = image(fileId, 0);
        item["customData"] = QJsonObject{{"vaultPath", path}};
        page.plan()->store()->pasteScene({{{item}}}, {250, 50});
    };
    const Images own{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}};
    check(page.plan()->files() == QVariantMap{{"red", "Media/Red square.png"}, {"blue", "Blue.png"}},
          "a drawing tells the file of each image");
    insert("lost", "Lost.png");
    check(page.ends(vault, 1, State::Saved) && vault.saves[0].images == own && page.shows(200, grey),
          "an image whose file is gone is inserted, but not listed");
    insert("odd", "Odd [1].png");
    check(page.ends(vault, 2, State::Saved) && vault.saves[1].images == own, "nor is one that no link can name");
    insert("not-an-id", "Green.png");
    check(page.ends(vault, 3, State::Saved) && vault.saves[2].images == own, "nor is one whose ID no drawing can list");
    insert("red", "Blue.png");
    check(page.ends(vault, 4, State::Saved) && vault.saves[3].images == own && page.shows(200, Qt::red),
          "one that the drawing has keeps the drawing's file");
    insert("green", "Green.png");
    Images all = own;
    all["green"] = "Green.png";
    check(page.ends(vault, 5, State::Saved) && vault.saves[4].images == all, "core is told the file of another");
    check(page.shows(200, Qt::green), "which shows its picture");
}

void cropping(const QString &directory) {
    Vault vault;
    vault.files["/v1/files/Blue.png"] = png(Qt::blue, {2000, 1000});
    Page page(vault, directory);
    check(page.shows(100, Qt::blue), "the picture is here");
    const auto *view = page.block->findChild<excalidraw::SceneView *>();
    excalidraw::SceneStore &store = *page.plan()->store();
    store.select({150, 50}, 1);
    store.startCrop(store.originalSize(view->pictures()));
    store.dispatch(excalidraw::CropImage{Qt::RightEdge, {-50, 0}});
    check(waitUntil([&] { return !vault.saves.isEmpty(); })
              && excalidraw::parseScene(vault.saves.last().scene)->elements[1].json["crop"]
                     == QJsonObject{{"x", 0},
                                    {"y", 0},
                                    {"width", 1000},
                                    {"height", 1000},
                                    {"naturalWidth", 2000},
                                    {"naturalHeight", 1000}},
          "a crop counts the pixels of the file, not those of the copy shown");
}

// A drawing of a red image, two pages of a PDF and one of a PDF that is gone.
struct Paged : Vault {
    static inline const QByteArray second = "/v1/pdf-pages/Books/My%20Book.pdf?page=2",
                                   part = "/v1/pdf-pages/Books/My%20Book.pdf?page=3&rect=10,20,110,70";
    Paged() {
        scene = sceneOf({image("red", 0), image("second", 100), image("part", 200), image("lost", 300)});
        images.remove("blue");
        pictures << "Books/My Book.pdf";
        pdfPages = {
            {"second", QJsonObject{{"path", "Books/My Book.pdf"}, {"page", 2}, {"rect", QJsonArray()}}},
            {"part", QJsonObject{{"path", "Books/My Book.pdf"}, {"page", 3}, {"rect", QJsonArray{10, 20, 110, 70}}}},
            {"lost", QJsonObject{{"path", "Lost.pdf"}, {"page", 1}}}};
        entries = {{"second", "[[My Book.pdf#page=2]]"}, {"part", "[[My Book.pdf#page=3&rect=10,20,110,70]]"}};
        files[second] = png(Qt::blue, {2000, 1000});
        files[part] = png(Qt::cyan, {400, 200});
    }
};

void paging(const QString &directory) {
    using State = DrawingStore::State;
    Paged vault;
    {
        Page page(vault, directory);
        check(page.shows(100, Qt::blue) && page.shows(200, Qt::cyan), "each PDF page shows its own picture");
        check(page.shows(0, Qt::red) && page.shows(300, grey), "a page of a missing PDF stays grey beside an image");
        page.deleteAt({50, 50});
        check(page.ends(vault, 1, State::Saved)
                  && vault.saves[0].images == std::map<QString, QString>{{"red", "Media/Red square.png"}}
                  && vault.saves[0].entries.size() == 2,
              "a save names a PDF page as its link and not as an image");
        check(page.shows(100, Qt::blue) && vault.asked(Paged::second) == 1, "it still shows, fetched once");

        vault.files[Paged::second] = png(Qt::green, {2000, 1000});
        ++vault.modified;
        page.workspace.refresh();
        check(page.shows(100, Qt::green), "an edited PDF shows as it is now");
        vault.pdfPages.remove("part");
        page.client.invalidate({"drawing", planPath});
        check(page.shows(200, grey), "a page that the drawing no longer lists leaves");
        vault.pdfPages["part"] = QJsonObject{{"path", "Books/My Book.pdf"}, {"page", 2}};
        page.client.invalidate({"drawing", planPath});
        check(page.shows(200, Qt::green), "and one that it lists again shows");

        const auto *view = page.block->findChild<excalidraw::SceneView *>();
        excalidraw::SceneStore &store = *page.plan()->store();
        store.select({150, 50}, 1);
        check(store.originalSize(view->pictures()) == QSizeF(2000, 1000), "a crop counts the pixels of core's picture");

        vault.down = "/v1/drawings/" + planPath.toLatin1();
        page.deleteAt({250, 50});
        check(page.ends(vault, 1, State::Failed), "an edit cannot be saved");
    }
    Page page(vault, directory);
    check(page.shows(100, Qt::green), "a PDF page shows in a drawing not saved before the app restarted");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    InkMarkdown::install();
    const QTemporaryDir directory;
    showing(directory.filePath("showing"));
    reconnecting(directory.filePath("reconnecting"));
    loading(directory.filePath("loading"));
    adding(directory.filePath("adding"));
    naming(directory.filePath("naming"));
    duplicating(directory.filePath("duplicating"));
    pasting(directory.filePath("pasting"));
    inserting(directory.filePath("inserting"));
    cropping(directory.filePath("cropping"));
    paging(directory.filePath("paging"));
    return failures ? 1 : 0;
}

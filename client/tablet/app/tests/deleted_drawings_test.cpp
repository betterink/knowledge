#include "DrawingStore.h"
#include "FakeCore.h"
#include "InkDatabase.h"
#include "InkDesign.h"
#include "InstanceCache.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <QtCore/QDebug>
#include <QtCore/QTemporaryDir>
#include <QtGui/QMouseEvent>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

namespace {

const QByteArray emptyVault = R"({"name":"vault","root":{"path":"","name":"vault","parent":null,"folderNote":null,)"
                              R"("format":"FOLDER","children":[]}})";

QList<QQuickItem *> descendants(const QQuickItem *item) {
    QList<QQuickItem *> all;
    for (QQuickItem *child : item->childItems())
        all << child << descendants(child);
    return all;
}

struct Screen {
    QQuickWindow &window;
    QQuickItem *showing(const QString &text) const {
        for (QQuickItem *each : descendants(window.contentItem()))
            if (each->isVisible() && each->property("text").toString() == text) return each;
        return nullptr;
    }
    bool shows(const QString &text) const {
        return waitUntil([&] { return showing(text) != nullptr; });
    }
    bool hides(const QString &text) const {
        return waitUntil([&] { return showing(text) == nullptr; });
    }
    void tap(const QPointF &at) const {
        QMouseEvent down(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &down);
        QCoreApplication::sendEvent(&window, &up);
    }
    // Taps visible text after a frame lays it out.
    bool press(const QString &text) const {
        if (!shows(text) || window.grabWindow().isNull()) return false;
        const QQuickItem *target = showing(text);
        tap(target->mapToScene(QPointF(target->width() / 2, target->height() / 2)));
        return true;
    }
};

void decides(const Screen &screen, const QStringList &created, const DrawingStore &saves) {
    const QString plan = "“Plan” was deleted, but has unsaved edits.";
    const QString failed = "Couldn't restore “Plan”: Publication is disabled";
    const QString sketch = "“Sketch” was deleted, but has unsaved edits.";
    check(screen.shows(plan) && !screen.showing(sketch), "a deleted drawing with unsaved edits is named");
    check(screen.press("Review") && screen.shows("Restore “Plan”?") && screen.hides(plan), "Review asks what to do");
    screen.tap({5, 5});
    check(screen.hides("Restore “Plan”?") && screen.shows(plan) && saves.deleted().size() == 2 && created.isEmpty(),
          "a tap outside decides nothing");
    check(screen.press("Review") && screen.press("Restore") && screen.shows(sketch) && created.isEmpty(),
          "a restore that fails makes way for the next drawing");
    check(screen.press("Review") && screen.shows("Restore “Sketch”?"), "the next drawing has its own question");
    check(screen.press("Discard edits") && screen.hides(sketch)
              && waitUntil([&] { return saves.deleted().size() == 1; }),
          "discarding drops the edits");
    check(screen.shows(failed) && screen.press("Review") && screen.shows("Restore “Plan”?"),
          "the failure is shown last, with its reason");
    check(screen.press("Restore") && screen.hides(failed), "a second try ends the notice");
    check(waitUntil([&] { return created == QStringList{"mine"}; }) && saves.deleted().isEmpty(),
          "the drawing is made again once");
}

} // namespace

int main(int argc, char **argv) {
    const TestApplication app(argc, argv);
    InkDesign::install(*qGuiApp);
    const QTemporaryDir directory;
    QString error;
    const auto cache = openInstanceCache(directory.path(), "aa11", &error);
    const auto ink = openInkDatabase(directory.path(), "aa11", &error);
    for (const auto &[id, path] : {std::pair{"a", "N/Plan.excalidraw.md"}, {"b", "Sketch.excalidraw"}})
        ink->exec("INSERT INTO drawing(file_id, request, path) VALUES(?, ?, ?)",
                  {id, api::encode(api::DrawingSave{"r", "h", "mine"}), path});
    QStringList created;
    bool refuses = true;
    FakeCore core;
    core.answer = [&](const CoreRequest &request) {
        if (request.path == "/v1/workspace") return CoreAnswer{200, emptyVault};
        const auto save = api::parse<api::DrawingSave>(request.body);
        if (!save || save->baseHash) return CoreAnswer{404, R"({"message":"No such file"})"};
        if (std::exchange(refuses, false)) return CoreAnswer{409, R"({"message":"Publication is disabled"})"};
        created << save->scene;
        return CoreAnswer{200, R"({"path":"N/Plan.excalidraw.md","hash":"h1","scene":"mine"})"};
    };
    HttpClient http(core.url());
    QueryClient queries(&http, *cache, 1 << 20, 5);
    VaultQueries::defineDrawings(queries);
    WorkspaceStore workspace(queries);
    DrawingStore saves(&http, queries, *ink, workspace, 5);
    QQuickWindow window;
    window.resize(600, 800);
    window.show();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import KnowledgeApp\nDeletedDrawings {}", QUrl());
    const std::unique_ptr<QObject> notice(component.createWithInitialProperties(
        {{"saves", QVariant::fromValue(&saves)}, {"parent", QVariant::fromValue(window.contentItem())}}));
    if (!notice) qFatal() << component.errors();
    decides({window}, created, saves);
    if (failures) return 1;
    qInfo() << "PASS: each deleted drawing with unsaved edits is restored or discarded, as the writer decides";
    return 0;
}

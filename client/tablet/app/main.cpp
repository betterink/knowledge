#include <QtGui/QGuiApplication>
#include <QtQuick/QQuickWindow>
#include <QtQml/QQmlApplicationEngine>
#include <QtCore/QTimer>
#include <QtCore/QDebug>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSysInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtQml/QQmlExtensionPlugin>
#include "AppSchema.h"
#include "ConnectionStore.h"
#include "ConversionOutbox.h"
#include "FileInkStates.h"
#include "InkDatabase.h"
#include "InkDesign.h"
#include "InkMarkdown.h"
#include "InstanceCache.h"
#include "TabletNavigation.h"
#include "Toolkit.h"
#include "EpaperDisplayControl.h"
#include "ConflictStore.h"
#include "DrawingStore.h"
#include "VaultEvents.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#ifdef KNOWLEDGE_THEATRE
#include "Session.h"
#endif
#include <memory>
#include <optional>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

namespace {

// The connection a JSON file describes; error says why there is none.
std::optional<Connection> readConnection(const QString &path, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return std::nullopt;
    }
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    const Connection connection{json["instance_id"].toString(),
                                json["name"].toString(),
                                json["token"].toString().toUtf8(),
                                {},
                                json["endpoints"].toVariant().toStringList()};
    if (!connection.instanceId.isEmpty() && !connection.name.isEmpty() && !connection.token.isEmpty()
        && !connection.endpoints.isEmpty() && !connection.endpoints.contains(QString()))
        return connection;
    *error = "needs instance_id, name, token and endpoints";
    return std::nullopt;
}

void prepareWindow(QQuickWindow &window, EpaperDisplayControl &displayControl, bool fullscreen) {
    // Pen taps reach buttons as mouse events; a drawing page takes its own first.
    (new TabletNavigation(&window, nullptr))->setParent(&window);
    QObject::connect(&window, &QQuickWindow::afterRendering, &displayControl, &EpaperDisplayControl::initialize,
                     static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    if (!fullscreen || !window.screen()) return;
    // Minimal embedded QPA backends need explicit geometry.
    window.setGeometry(window.screen()->geometry());
    window.showFullScreen();
}

} // namespace

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) == "--probe") {
            qInfo() << "knowledge; compiled Qt" << QT_VERSION_STR << "runtime Qt" << qVersion() << "architecture"
                    << QSysInfo::currentCpuArchitecture();
            return 0;
        }
    }
    QCoreApplication::setAttribute(Qt::AA_SynthesizeMouseForUnhandledTabletEvents, true);
    QGuiApplication app(argc, argv);
    app.setApplicationName("knowledge");
    InkDesign::install(app);
    InkMarkdown::install();
    const bool fullscreen = app.arguments().contains("--fullscreen");
    const bool smokeTest = app.arguments().contains("--smoke-test");
    const qsizetype connectionFlag = app.arguments().indexOf("--connection");
    // Development runs get a fresh database that no other build has migrated.
    std::optional<QTemporaryDir> throwawayData;
    if (smokeTest || connectionFlag >= 0) throwawayData.emplace();
    const QString dataPath =
        throwawayData ? throwawayData->path() : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString databasePath = dataPath + "/knowledge.db";
    QString error;
    const auto database = Database::open(databasePath, AppSchema::migrations, &error);
    if (!database) {
        qCritical().noquote() << "Database" << databasePath << "failed:" << error;
        return 1;
    }
    qInfo().noquote() << "Database:" << databasePath;
    ConnectionStore connectionStore(*database);
    if (connectionFlag >= 0) {
        const QString file = app.arguments().value(connectionFlag + 1);
        const auto connection = readConnection(file, &error);
        if (!connection || !connectionStore.save(*connection)) {
            qCritical().noquote() << "Connection" << file << "failed:" << (connection ? database->lastError() : error);
            return 1;
        }
    }
    const auto connections = connectionStore.list();
    if (!connections) {
        qCritical().noquote() << "Connections failed:" << database->lastError();
        return 1;
    }
    QString server;
    QString instanceId;
    std::unique_ptr<HttpClient> http;
    if (!connections->isEmpty()) {
        const Connection &connection = connections->first();
        server = connection.endpoints.first();
        instanceId = connection.instanceId;
        http = std::make_unique<HttpClient>(QUrl(server), 15000, instanceId, connection.token);
    }
    const auto cache = openInstanceCache(dataPath, instanceId, &error);
    if (!cache) {
        qCritical().noquote() << "Cache for" << instanceId << "failed:" << error;
        return 1;
    }
    const auto inkDatabase = openInkDatabase(dataPath, instanceId, &error);
    if (!inkDatabase) {
        qCritical().noquote() << "Ink of" << instanceId << "failed:" << error;
        return 1;
    }
    VaultEvents vaultEvents(http.get());
    QueryClient queryClient(http.get(), *cache, 32 * 1024 * 1024);
    VaultQueries::defineFiles(queryClient);
    VaultQueries::defineDrawings(queryClient);
    VaultQueries::defineChanges(queryClient);
    VaultQueries::defineViews(queryClient);
    VaultQueries::follow(vaultEvents, queryClient);
    WorkspaceStore workspaceStore(queryClient);
    FileInkStates fileInkStates(*inkDatabase);
    fileInkStates.follow(workspaceStore);
    if (http) ConversionOutbox::serve(fileInkStates, *http, vaultEvents);
    ConflictStore conflictStore(http.get(), queryClient);
    DrawingStore drawingStore(http.get(), queryClient, *inkDatabase);
    QObject::connect(&vaultEvents, &VaultEvents::ready, &drawingStore, &DrawingStore::resume);
    Ink::registerTypes();
    EpaperDisplayControl displayControl;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {"workspaceStore", QVariant::fromValue(&workspaceStore)},
        {"queryClient", QVariant::fromValue(&queryClient)},
        {"fileInkStates", QVariant::fromValue(&fileInkStates)},
        {"conflictStore", QVariant::fromValue(&conflictStore)},
        {"drawingStore", QVariant::fromValue(&drawingStore)},
        {"server", server},
        {"fullscreen", fullscreen},
        {"displayControl", QVariant::fromValue(&displayControl)},
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app, [&](QObject *root) {
        if (auto *window = qobject_cast<QQuickWindow *>(root)) prepareWindow(*window, displayControl, fullscreen);
    });
#ifdef KNOWLEDGE_THEATRE
    std::optional<theatre::Session> session;
    if (const QUrl theatreServer(qEnvironmentVariable("THEATRE_SERVER")); !theatreServer.isEmpty()) {
        app.setQuitOnLastWindowClosed(false);
        session.emplace(engine, theatreServer, QStringList{"KnowledgeApp", "Ink.Design", "Ink.Markdown"});
        session->load("KnowledgeApp", "Main");
    } else
#endif
    {
        QObject::connect(
            &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
            Qt::QueuedConnection);
        engine.loadFromModule("KnowledgeApp", "Main");
        if (engine.rootObjects().isEmpty()) return 1;
    }
    if (smokeTest) QTimer::singleShot(500, &app, &QCoreApplication::quit);
    const int result = app.exec();
    displayControl.shutdown();
    return result;
}

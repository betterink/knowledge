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
#include "InstanceBrowser.h"
#include "InstanceCache.h"
#include "MediaProvider.h"
#include "PairingStore.h"
#include "PowerButton.h"
#include "TabletNavigation.h"
#include "Toolkit.h"
#include "EpaperDisplayControl.h"
#include "ConflictStore.h"
#include "DrawingStore.h"
#include "LibraryStore.h"
#include "VaultEvents.h"
#include "VaultMedia.h"
#include "VaultQueries.h"
#include "Watchdog.h"
#include "WorkspaceStore.h"
#ifdef KNOWLEDGE_THEATRE
#include "Session.h"
#endif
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

// Shows the Pairing Screen until a connection is saved or the user exits.
int pairInstance(ConnectionStore &connectionStore, EpaperDisplayControl &displayControl, bool fullscreen,
                 bool smokeTest) {
    PairingStore pairingStore(connectionStore);
    InstanceBrowser browser;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {"pairingStore", QVariant::fromValue(&pairingStore)},
        {"instances", QVariant::fromValue(browser.instances())},
        {"fullscreen", fullscreen},
    });
    engine.loadFromModule("KnowledgeApp", "PairingWindow");
    if (engine.rootObjects().isEmpty()) return 1;
    prepareWindow(*qobject_cast<QQuickWindow *>(engine.rootObjects().first()), displayControl, fullscreen);
    QObject::connect(&pairingStore, &PairingStore::paired, qApp, [] { QCoreApplication::exit(0); });
    if (smokeTest) QTimer::singleShot(500, qApp, &QCoreApplication::quit);
    return QCoreApplication::exec();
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
    Watchdog::start(app);
    PowerButton::exitOnHold();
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
    EpaperDisplayControl displayControl;
    const auto finish = [&displayControl](int result) {
        displayControl.shutdown();
        return result;
    };
    auto connections = connectionStore.list();
    int pairingResult = 0;
    if (connections && connections->isEmpty()) {
        pairingResult = pairInstance(connectionStore, displayControl, fullscreen, smokeTest);
        connections = connectionStore.list();
    }
    if (!connections) {
        qCritical().noquote() << "Connections failed:" << database->lastError();
        return finish(1);
    }
    if (connections->isEmpty()) return finish(pairingResult);
    const QString server = connections->first().endpoints.first();
    const QString instanceId = connections->first().instanceId;
    HttpClient http(QUrl(server), 15000, instanceId, connections->first().token);
    const auto cache = openInstanceCache(dataPath, instanceId, &error);
    if (!cache) {
        qCritical().noquote() << "Cache for" << instanceId << "failed:" << error;
        return finish(1);
    }
    const auto inkDatabase = openInkDatabase(dataPath, instanceId, &error);
    if (!inkDatabase) {
        qCritical().noquote() << "Ink of" << instanceId << "failed:" << error;
        return finish(1);
    }
    VaultEvents vaultEvents(&http);
    QueryClient queryClient(&http, *cache, 32 * 1024 * 1024);
    VaultQueries::defineFiles(queryClient);
    VaultQueries::defineDrawings(queryClient);
    VaultQueries::defineLibraries(queryClient);
    VaultQueries::defineChanges(queryClient);
    VaultQueries::defineViews(queryClient);
    VaultQueries::follow(vaultEvents, queryClient);
    WorkspaceStore workspaceStore(queryClient);
    FileInkStates fileInkStates(*inkDatabase);
    fileInkStates.follow(workspaceStore);
    ConversionOutbox::serve(fileInkStates, http, vaultEvents);
    ConflictStore conflictStore(&http, queryClient);
    DrawingStore drawingStore(&http, queryClient, *inkDatabase, workspaceStore);
    QObject::connect(&vaultEvents, &VaultEvents::ready, &drawingStore, &DrawingStore::resume);
    LibraryStore libraryStore(&http, queryClient, workspaceStore);
    QObject::connect(&vaultEvents, &VaultEvents::ready, &libraryStore, &LibraryStore::resume);
    Ink::registerTypes();
    QQmlApplicationEngine engine;
    engine.addImageProvider(VaultMedia::provider,
                            VaultMedia::create(&http, workspaceStore, dataPath + "/media/" + instanceId));
    engine.setInitialProperties({
        {"workspaceStore", QVariant::fromValue(&workspaceStore)},
        {"queryClient", QVariant::fromValue(&queryClient)},
        {"fileInkStates", QVariant::fromValue(&fileInkStates)},
        {"conflictStore", QVariant::fromValue(&conflictStore)},
        {"drawingStore", QVariant::fromValue(&drawingStore)},
        {"libraryStore", QVariant::fromValue(&libraryStore)},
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
        if (engine.rootObjects().isEmpty()) return finish(1);
    }
    if (smokeTest) QTimer::singleShot(500, &app, &QCoreApplication::quit);
    return finish(app.exec());
}

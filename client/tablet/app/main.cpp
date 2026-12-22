#include <QtGui/QGuiApplication>
#include <QtQuick/QQuickWindow>
#include <QtQml/QQmlApplicationEngine>
#include <QtCore/QTimer>
#include <QtCore/QDebug>
#include <QtCore/QSysInfo>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtQml/QQmlExtensionPlugin>
#include "InkDesign.h"
#include "InkMarkdown.h"
#include "Toolkit.h"
#include "EpaperDisplayControl.h"
#include "ConflictStore.h"
#include "VaultEvents.h"
#include "VaultQueries.h"
#include "WorkspaceStore.h"
#include <memory>
#include <optional>

Q_IMPORT_QML_PLUGIN(Ink_QueryPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)
Q_IMPORT_QML_PLUGIN(KnowledgeAppPlugin)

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
    // The smoke test gets a fresh database that no other build has migrated.
    std::optional<QTemporaryDir> smokeData;
    if (smokeTest) smokeData.emplace();
    const QString dataPath =
        smokeData ? smokeData->path() : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString databasePath = dataPath + "/knowledge.db";
    QString error;
    const auto database = Database::open(databasePath, VaultQueries::migrations, &error);
    if (!database) {
        qCritical().noquote() << "Database" << databasePath << "failed:" << error;
        return 1;
    }
    qInfo().noquote() << "Database:" << databasePath;
    const QString server = qEnvironmentVariable("KNOWLEDGE_SERVER");
    const auto http = server.isEmpty() ? nullptr : std::make_unique<HttpClient>(QUrl(server));
    VaultEvents vaultEvents(http.get());
    QueryClient queryClient(http.get(), *database, 32 * 1024 * 1024);
    VaultQueries::defineFiles(queryClient);
    VaultQueries::defineSources(queryClient, [](const QString &) { return QStringList(); });
    VaultQueries::defineViews(queryClient);
    VaultQueries::follow(vaultEvents, queryClient);
    WorkspaceStore workspaceStore(queryClient);
    ConflictStore conflictStore(http.get(), queryClient);
    Ink::registerTypes();
    EpaperDisplayControl displayControl;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {"workspaceStore", QVariant::fromValue(&workspaceStore)},
        {"queryClient", QVariant::fromValue(&queryClient)},
        {"conflictStore", QVariant::fromValue(&conflictStore)},
        {"server", server},
        {"fullscreen", fullscreen},
    });
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.loadFromModule("KnowledgeApp", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (window) {
        QObject::connect(window, &QQuickWindow::afterRendering, &displayControl, &EpaperDisplayControl::initialize,
                         static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
        if (fullscreen && window->screen()) {
            // Minimal embedded QPA backends need explicit geometry.
            window->setGeometry(window->screen()->geometry());
            window->showFullScreen();
        }
    }
    if (smokeTest) QTimer::singleShot(500, &app, &QCoreApplication::quit);
    const int result = app.exec();
    displayControl.shutdown();
    return result;
}

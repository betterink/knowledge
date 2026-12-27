#include "InkDesign.h"
#include "SceneStore.h"
#include "TabletNavigation.h"
#include <QtCore/QFile>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtQml/QQmlExtensionPlugin>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickView>

Q_IMPORT_QML_PLUGIN(Ink_ExcalidrawPlugin)
Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

// Edits the tests' scene, or --file <json>, without saving it.
// --grab <png> saves the window and quits.
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    InkDesign::install(app);
    const QStringList arguments = app.arguments();
    const auto option = [&](const QString &name, const QString &otherwise) {
        const qsizetype index = arguments.indexOf(name);
        return index >= 0 ? arguments.value(index + 1) : otherwise;
    };
    QFile file(option("--file", ":/gallery/scene.json"));
    const auto scene =
        file.open(QIODevice::ReadOnly) ? excalidraw::parseScene(QString::fromUtf8(file.readAll())) : std::nullopt;
    if (!scene) {
        qCritical().noquote() << file.fileName() << "is not an Excalidraw scene";
        return 1;
    }
    excalidraw::SceneStore store(*scene, [](const excalidraw::Scene &) { return true; });
    QQuickView window;
    TabletNavigation navigation(&window, nullptr);
    window.setResizeMode(QQuickView::SizeRootObjectToView);
    window.resize(900, 1200);
    window.setInitialProperties({{"store", QVariant::fromValue(&store)}});
    window.loadFromModule("Ink.Excalidraw", "Workspace");
    if (window.status() != QQuickView::Ready) return 1;
    QObject::connect(window.rootObject(), SIGNAL(closed()), &app, SLOT(quit()));
    window.show();
    if (const QString path = option("--grab", {}); !path.isEmpty())
        QTimer::singleShot(500, &app, [&window, path] {
            const bool saved = window.grabWindow().save(path);
            qInfo().noquote() << (saved ? "Saved" : "Could not save") << path;
            QCoreApplication::exit(saved ? 0 : 1);
        });
    if (arguments.contains("--smoke-test")) QTimer::singleShot(500, &app, &QCoreApplication::quit);
    return app.exec();
}

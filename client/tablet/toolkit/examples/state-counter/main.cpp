#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_StatePlugin)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QQmlApplicationEngine firstEngine;
    QQmlApplicationEngine secondEngine;
    firstEngine.loadFromModule("StateCounter", "Main");
    secondEngine.loadFromModule("StateCounter", "Main");
    if (firstEngine.rootObjects().isEmpty() || secondEngine.rootObjects().isEmpty()) return 1;

    QObject *first = firstEngine.rootObjects().first();
    QObject *second = secondEngine.rootObjects().first();
    const auto shows = [](const QObject *root, int count) {
        return root->property("first").toInt() == count && root->property("secondCount").toInt() == count;
    };
    if (!shows(first, 0) || !shows(second, 0)) return 1;
    if (!QMetaObject::invokeMethod(first, "increment") || !shows(first, 1) || !shows(second, 0)) return 1;
    qInfo() << first->property("title").toString() << "- first engine: 1, 1; second engine: 0, 0";
    return 0;
}

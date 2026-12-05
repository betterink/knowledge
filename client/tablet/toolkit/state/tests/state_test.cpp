#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_StatePlugin)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"qml(
        import QtQml
        import Ink.State

        QtObject {
            id: test
            property int notifications: 0
            property int labelNotifications: 0
            readonly property string label: store.snapshot.label ?? "drafts"
            onLabelChanged: labelNotifications++
            property bool coherent: false
            property bool nestedAccepted: true
            readonly property int first: store.snapshot.count ?? 0
            property QtObject second: QtObject {
                readonly property int count: store.snapshot.count ?? 0
            }

            property StateStore store: StateStore {
                id: store
                onSnapshotChanged: {
                    test.notifications++
                    const value = snapshot
                    test.coherent = value.count === 1 && value.items[0].name === "draft"
                    test.nestedAccepted = replace({count: 2})
                }
            }

            function run(): string {
                if (Object.keys(store.snapshot).length !== 0)
                    return "store should start empty"

                const initialLabelNotifications = labelNotifications
                const input = {count: 1, items: [{name: "draft"}]}
                if (!store.replace(input))
                    return "replacement should commit"
                if (!coherent || notifications !== 1 || nestedAccepted)
                    return "notification should see the complete commit and reject nested writes"
                if (first !== 1 || second.count !== 1)
                    return "both bindings should update"
                if (labelNotifications !== initialLabelNotifications)
                    return "unchanged projection should be silent"

                input.items[0].name = "changed"
                const copy = store.snapshot
                copy.items[0].name = "changed again"
                if (store.snapshot.items[0].name !== "draft" || notifications !== 1)
                    return "nested values should be detached across the store boundary"
                if (store.replace({items: [{name: "draft"}], count: 1}) || notifications !== 1)
                    return "equal replacement should be silent"
                return ""
            }
        }
    )qml",
                      QUrl(QStringLiteral("qrc:/StateTest.qml")));
    const std::unique_ptr<QObject> root(component.create());
    if (!root) {
        qCritical().noquote() << component.errorString();
        return 1;
    }
    QString error;
    if (!QMetaObject::invokeMethod(root.get(), "run", qReturnArg(error))) return 1;
    if (!error.isEmpty()) {
        qCritical().noquote() << error;
        return 1;
    }
    return 0;
}

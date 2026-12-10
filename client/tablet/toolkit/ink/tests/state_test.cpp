#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"qml(
        import QtQml
        import Ink.Strokes

        QtObject {
            id: test
            property int notifications: 0
            readonly property string strokeId: "0b6f8c3e-6a1f-4f7e-9a8e-1f2d3c4b5a69"
            readonly property string groupId: "7d1e2f3a-4b5c-4d6e-8f70-8192a3b4c5d6"
            readonly property var capture: ({ id: strokeId, sourceHash: "s1", points: [{ x: 1, y: 2, pressure: 0.5 }] })
            property NoteInkState ink: NoteInkState {
                onChanged: test.notifications++
            }

            function run(): string {
                if (ink.strokes.length !== 0 || ink.originMs !== undefined)
                    return "ink should start empty"
                ink.startClock(5)
                ink.startClock(9)
                if (ink.originMs !== 5 || notifications !== 1)
                    return "the first clock start should win and notify once"
                ink.draw(capture, groupId)
                ink.draw(capture, groupId)
                const stroke = ink.strokes[0]
                if (ink.strokes.length !== 1 || notifications !== 2 || stroke.id !== strokeId
                        || stroke.groupId !== groupId || stroke.points[0].y !== 2)
                    return "drawing should add one stroke with its id and group and notify once"
                ink.erase([strokeId])
                ink.erase([strokeId])
                if (ink.strokes.length !== 0 || notifications !== 3)
                    return "erasing should remove the stroke and notify once"
                return ""
            }
        }
    )qml",
                      QUrl(QStringLiteral("qrc:/NoteInkStateTest.qml")));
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

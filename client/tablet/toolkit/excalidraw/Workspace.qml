pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Edits one drawing, over the whole of its parent.
Rectangle {
    id: workspace
    required property SceneStore store
    signal closed

    readonly property var tools: [
        { value: SceneCanvas.Tool.Select, icon: "mouse-pointer-2", text: "Select" },
        { value: SceneCanvas.Tool.Pen, icon: "pen-line", text: "Pen" },
        { value: SceneCanvas.Tool.Eraser, icon: "eraser", text: "Eraser" },
        { value: SceneCanvas.Tool.Rectangle, icon: "square", text: "Rectangle" },
        { value: SceneCanvas.Tool.Ellipse, icon: "circle", text: "Ellipse" },
        { value: SceneCanvas.Tool.Diamond, icon: "diamond", text: "Diamond" },
        { value: SceneCanvas.Tool.Line, icon: "minus", text: "Line" },
        { value: SceneCanvas.Tool.Arrow, icon: "move-up-right", text: "Arrow" },
        { value: SceneCanvas.Tool.Hand, icon: "hand", text: "Hand" }
    ]
    // Excalidraw's own quick picks, as its files name them.
    readonly property var colors: [
        { value: "#1e1e1e", text: "Black" },
        { value: "#e03131", text: "Red" },
        { value: "#2f9e44", text: "Green" },
        { value: "#1971c2", text: "Blue" },
        { value: "#f08c00", text: "Orange" }
    ]
    readonly property var widths: [{ value: 1, text: "Thin" }, { value: 2, text: "Medium" }, { value: 4, text: "Thick" }]
    property string strokeColor: colors[0].value
    property real strokeWidth: widths[0].value

    // An edit under a held selection would misplace it.
    readonly property bool canEdit: store.writable && !editor.isSelecting

    anchors.fill: parent
    color: Tokens.paper

    component Command: IconButton {
        icon.color: enabled ? Tokens.ink : Tokens.ink3
    }

    // Keeps touches from what lies under the workspace.
    MouseArea {
        anchors.fill: parent
    }
    Row {
        x: Tokens.space8
        y: Tokens.space8
        spacing: Tokens.space8
        Button {
            text: "Done"
            onClicked: workspace.closed()
        }
        Command {
            text: "Undo"
            icon.name: "undo-2"
            enabled: workspace.canEdit && workspace.store.canUndo
            onClicked: workspace.store.undo()
        }
        Command {
            text: "Redo"
            icon.name: "redo-2"
            enabled: workspace.canEdit && workspace.store.canRedo
            onClicked: workspace.store.redo()
        }
        Command {
            text: "Delete"
            icon.name: "trash-2"
            enabled: workspace.canEdit && workspace.store.hasSelection
            onClicked: workspace.store.deleteSelection()
        }
    }
    Row {
        anchors.right: workspace.right
        anchors.rightMargin: Tokens.space8
        y: Tokens.space8
        spacing: Tokens.space16
        Row {
            Repeater {
                model: workspace.widths
                IconButton {
                    id: step
                    required property var modelData
                    text: modelData.text
                    checked: workspace.strokeWidth === modelData.value
                    onClicked: workspace.strokeWidth = modelData.value
                    contentItem: Item {
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: Tokens.stroke * step.modelData.value
                            color: Tokens.ink
                        }
                    }
                }
            }
        }
        Row {
            Repeater {
                model: workspace.colors
                IconButton {
                    id: swatch
                    required property var modelData
                    text: modelData.text
                    checked: workspace.strokeColor === modelData.value
                    onClicked: workspace.strokeColor = modelData.value
                    contentItem: Rectangle {
                        color: swatch.modelData.value
                    }
                }
            }
        }
        Row {
            IconButton {
                text: "Zoom out"
                icon.name: "minus"
                onClicked: editor.view.zoomBy(0.8)
            }
            IconButton {
                text: "Zoom in"
                icon.name: "plus"
                onClicked: editor.view.zoomBy(1.25)
            }
            IconButton {
                text: "Fit"
                icon.name: "scan"
                onClicked: editor.fit()
            }
        }
    }
    Column {
        x: Tokens.space8
        y: Tokens.headerHeight + Tokens.space12
        spacing: Tokens.space8
        Repeater {
            model: workspace.tools
            IconButton {
                required property var modelData
                text: modelData.text
                icon.name: modelData.icon
                checked: editor.tool === modelData.value
                onClicked: editor.tool = modelData.value
            }
        }
    }
    SceneEditor {
        id: editor
        x: Tokens.railWidth
        y: Tokens.headerHeight
        width: workspace.width - x
        height: workspace.height - y
        store: workspace.store
        style: ({ strokeColor: workspace.strokeColor, strokeWidth: workspace.strokeWidth })
        function fit() {
            view.center(Tokens.scale)
        }
        onWidthChanged: fit()
        onHeightChanged: fit()
        Component.onCompleted: fit()
    }
    Rule {
        y: Tokens.headerHeight - height
        width: workspace.width
    }
    Rule {
        vertical: true
        x: Tokens.railWidth - width
        y: Tokens.headerHeight
        height: editor.height
    }
    T.Action {
        id: resave
        text: "Retry"
        onTriggered: workspace.store.resave()
    }
    Toast {
        id: unsaved
        // Stays until the drawing is saved.
        duration: 0x7fffffff
        parent: editor
    }
    Connections {
        target: workspace.store
        function onSaveSettled() {
            // Retry closes the toast after it has run.
            if (workspace.store.writable) unsaved.close()
            else Qt.callLater(unsaved.show, "Couldn't save your drawing, so the pen is off.", resave)
        }
    }
}

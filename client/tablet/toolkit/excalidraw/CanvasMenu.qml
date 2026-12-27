pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Opens what belongs to the drawing as a whole.
IconButton {
    id: menu
    required property SceneStore store
    // Excalidraw's own quick picks.
    readonly property var colors: [
        { value: "#ffffff", text: "White paper" },
        { value: "#f8f9fa", text: "Grey paper" },
        { value: "#f5faff", text: "Blue paper" },
        { value: "#fffce8", text: "Yellow paper" },
        { value: "#fdf8f6", text: "Bronze paper" }
    ]
    text: "Canvas"
    contentItem: VectorPath {
        path: "M2 3 H22 M21 3 V14 A2 2 0 0 1 19 16 H5 A2 2 0 0 1 3 14 V3 M7 21 L12 16 L17 21"
        color: menu.enabled ? Tokens.ink : Tokens.ink3
    }
    onClicked: panel.open()
    Panel {
        id: panel
        x: menu.width
        y: menu.height - height
        contentItem: Row {
            Column {
                spacing: Tokens.space4
                InkText {
                    leftPadding: Tokens.space8
                    variant: "small"
                    text: "Canvas background"
                }
                Row {
                    Repeater {
                        model: menu.colors
                        IconButton {
                            id: pick
                            required property var modelData
                            text: modelData.text
                            checked: menu.store.canvasColor === modelData.value
                            contentItem: Swatch { color: pick.modelData.value }
                            onClicked: menu.store.setCanvasColor(modelData.value)
                        }
                    }
                    MoreColors {
                        text: "More paper colours"
                        picks: menu.colors
                        current: menu.store.canvasColor
                        color: menu.store.colorOf(current)
                        onChosen: color => menu.store.setCanvasColor(color)
                    }
                }
            }
            IconButton {
                text: "Close"
                icon.name: "x"
                onClicked: panel.close()
            }
        }
    }
}

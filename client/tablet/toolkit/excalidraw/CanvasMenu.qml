pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Opens what belongs to the drawing as a whole.
IconButton {
    id: menu
    required property SceneStore store
    // As in Excalidraw, never together with the grid.
    readonly property bool snapsToObjects: wantsObjects && !store.hasGrid
    property bool wantsObjects: false
    // This palette waits for a colour of the drawing.
    signal pickWanted(palette: MoreColors)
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
                Title { text: "Canvas background" }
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
                        id: papers
                        text: "More paper colours"
                        picks: menu.colors
                        current: menu.store.canvasColor
                        color: menu.store.colorOf(current)
                        onChosen: color => menu.store.setCanvasColor(color)
                        onPickWanted: {
                            panel.close()
                            menu.pickWanted(papers)
                        }
                    }
                }
                Title { text: "Snap to" }
                Row {
                    IconButton {
                        text: "Grid"
                        checked: menu.store.hasGrid
                        contentItem: VectorPath { path: "M3 3 H21 V21 H3 Z M3 9 H21 M3 15 H21 M9 3 V21 M15 3 V21" }
                        onClicked: {
                            menu.wantsObjects = false
                            menu.store.hasGrid = !menu.store.hasGrid
                        }
                    }
                    IconButton {
                        text: "Objects"
                        checked: menu.snapsToObjects
                        contentItem: VectorPath {
                            path: "M6 15 L2 11 L8.8 4.2 A7.8 7.8 0 0 1 19.8 15.2 L13 22 L9 18 L15.4 11.6 A2.1 2.1 0 0 0 12.4 8.6 L6 15 M5 8 L9 12 M12 15 L16 19"
                        }
                        onClicked: {
                            menu.wantsObjects = !menu.snapsToObjects
                            menu.store.hasGrid = false
                        }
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

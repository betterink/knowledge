pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Every colour of Excalidraw's picker, a family in each column from light to dark.
Row {
    id: grid
    // The checked colour, as Excalidraw's files name it.
    property string current
    signal chosen(color: string)

    readonly property var plain: [
        { value: "transparent", text: "Transparent" },
        { value: "#ffffff", text: "White" },
        { value: "#1e1e1e", text: "Black" }
    ]
    readonly property var families: [
        { name: "Grey", shades: ["#f8f9fa", "#e9ecef", "#ced4da", "#868e96", "#343a40"] },
        { name: "Bronze", shades: ["#f8f1ee", "#eaddd7", "#d2bab0", "#a18072", "#846358"] },
        { name: "Cyan", shades: ["#e3fafc", "#99e9f2", "#3bc9db", "#15aabf", "#0c8599"] },
        { name: "Blue", shades: ["#e7f5ff", "#a5d8ff", "#4dabf7", "#228be6", "#1971c2"] },
        { name: "Violet", shades: ["#f3f0ff", "#d0bfff", "#9775fa", "#7950f2", "#6741d9"] },
        { name: "Grape", shades: ["#f8f0fc", "#eebefa", "#da77f2", "#be4bdb", "#9c36b5"] },
        { name: "Pink", shades: ["#fff0f6", "#fcc2d7", "#f783ac", "#e64980", "#c2255c"] },
        { name: "Green", shades: ["#ebfbee", "#b2f2bb", "#69db7c", "#40c057", "#2f9e44"] },
        { name: "Teal", shades: ["#e6fcf5", "#96f2d7", "#38d9a9", "#12b886", "#099268"] },
        { name: "Yellow", shades: ["#fff9db", "#ffec99", "#ffd43b", "#fab005", "#f08c00"] },
        { name: "Orange", shades: ["#fff4e6", "#ffd8a8", "#ffa94d", "#fd7e14", "#e8590c"] },
        { name: "Red", shades: ["#fff5f5", "#ffc9c9", "#ff8787", "#fa5252", "#e03131"] }
    ]

    component Shade: IconButton {
        id: shade
        required property string value
        checked: grid.current === value
        contentItem: Swatch { color: shade.value }
        onClicked: grid.chosen(value)
    }

    Column {
        Repeater {
            model: grid.plain
            Shade {
                required property var modelData
                value: modelData.value
                text: modelData.text
            }
        }
    }
    Repeater {
        model: grid.families
        Column {
            id: family
            required property var modelData
            Repeater {
                model: family.modelData.shades
                Shade {
                    required property string modelData
                    required property int index
                    value: modelData
                    text: family.modelData.name + " " + (index + 1)
                }
            }
        }
    }
}

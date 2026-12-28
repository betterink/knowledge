import QtQuick
import Ink.Design

// Opens the whole palette and shows a colour that is none of the picks beside it.
IconButton {
    id: more
    required property var picks
    // As Excalidraw's files name it, or empty.
    required property string current
    // The same for QML.
    required property color color
    signal chosen(color: string)

    checked: current !== "" && !picks.some(pick => pick.value === current)
    contentItem: Item {
        Swatch {
            anchors.fill: parent
            visible: more.checked
            color: more.color
        }
        VectorPath {
            anchors.fill: parent
            visible: !more.checked
            path: "M3 3 H10 V10 H3 Z M14 3 H21 V10 H14 Z M3 14 H10 V21 H3 Z M17.5 14 V21 M14 17.5 H21"
        }
    }
    onClicked: shades.open()
    Panel {
        id: shades
        y: more.height
        contentItem: ColorGrid {
            current: more.current
            onChosen: color => {
                shades.close()
                more.chosen(color)
            }
        }
    }
}

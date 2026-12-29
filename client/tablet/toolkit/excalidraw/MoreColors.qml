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
    // The writer wants a colour of the drawing instead.
    signal pickWanted

    // What was typed as Excalidraw's files name it, or empty.
    function named(typed: string): string {
        const name = typed.toLowerCase()
        // One or two digits each, the alpha last.
        const isHex = /^#?(([0-9a-f]{3}){1,2}|([0-9a-f]{4}){1,2})$/.test(name)
        return name === "transparent" ? name : isHex ? "#" + name.replace("#", "") : ""
    }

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
        // What was typed last, if it names no colour.
        property string refused
        function choose(color: string) {
            shades.close()
            more.chosen(color)
        }
        y: more.height
        onAboutToShow: refused = ""
        contentItem: Column {
            spacing: Tokens.space8
            ColorGrid {
                current: more.current
                onChosen: color => shades.choose(color)
            }
            Row {
                spacing: Tokens.space8
                IconButton {
                    id: field
                    text: "Hex colour"
                    implicitWidth: Tokens.dp(160)
                    contentItem: InkText {
                        verticalAlignment: Text.AlignVCenter
                        text: shades.refused || more.current
                    }
                    background: Rectangle {
                        color: field.down ? Tokens.wash : Tokens.paper
                        border.width: Tokens.hairline
                        border.color: Tokens.ink
                    }
                    onClicked: {
                        typing.text = shades.refused
                        typing.open()
                    }
                }
                Button {
                    text: "Pick from drawing"
                    onClicked: {
                        shades.close()
                        more.pickWanted()
                    }
                }
            }
            InkText {
                visible: shades.refused !== ""
                variant: "small"
                text: "Use 3, 4, 6 or 8 digits, or transparent"
            }
        }
    }
    TextEntry {
        id: typing
        // Keeps the pen and fingers off everything behind it.
        modal: true
        placeholder: more.current || "Hex colour"
        onAccepted: text => {
            const typed = text.trim(), color = more.named(typed)
            if (color) shades.choose(color)
            else shades.refused = typed
        }
    }
}

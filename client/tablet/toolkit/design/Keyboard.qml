pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// On-screen keys; the host holds the text.
T.Pane {
    id: keyboard
    signal typed(string text)
    signal backspace()
    signal newline()
    signal done()

    property string mode: "lower"
    // The mode a key leads to; other keys keep it.
    readonly property var transitions: ({
        lower: { "Shift": "shifted", "123": "symbols" },
        shifted: { "Shift": "caps", "123": "symbols", "text": "lower" },
        caps: { "Shift": "lower", "123": "symbols" },
        symbols: { "ABC": "lower" }
    })
    readonly property bool capital: mode === "shifted" || mode === "caps"
    // Layers share one grid, so keys are never rebuilt.
    readonly property var layers: ({
        letters: [[..."qwertyuiop", "Delete"], [..."asdfghjkl", "Return"],
            ["Shift", ..."zxcvbnm,.'?"], ["123", "[", "]", "Space", "|", "\\", "Done"]],
        symbols: [[..."1234567890", "Delete"], [..."-/:;()$&@", "Return"],
            [..."\"#%*+=_!,.'?"], ["ABC", "[", "]", "Space", "{", "}", "Done"]]
    })
    readonly property var keys: mode === "symbols" ? layers.symbols : layers.letters
    // Columns a wide key spans, of 12.
    readonly property var spans: ({ "Delete": 2, "Return": 2.5, "123": 2, "ABC": 2, "Space": 4, "Done": 2 })
    readonly property real column: (availableWidth + Tokens.space8) / 12

    function label(key: string): string {
        if (key.length === 1) return keyboard.capital ? key.toUpperCase() : key
        return key === "Shift" && keyboard.mode === "caps" ? "Caps" : key
    }
    function press(key: string) {
        const text = key === "Space" ? " " : key.length === 1 ? keyboard.label(key) : ""
        keyboard.mode = keyboard.transitions[keyboard.mode][text ? "text" : key] ?? keyboard.mode
        if (text) keyboard.typed(text)
        else if (key === "Delete") keyboard.backspace()
        else if (key === "Return") keyboard.newline()
        else if (key === "Done") keyboard.done()
    }

    padding: Tokens.space8
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    background: Rectangle {
        color: Tokens.paper
    }
    contentItem: Column {
        id: rows
        spacing: Tokens.space8
        Repeater {
            model: 4
            Row {
                id: row
                required property int index
                anchors.right: rows.right
                spacing: Tokens.space8
                Repeater {
                    model: keyboard.keys[row.index].length
                    T.AbstractButton {
                        id: button
                        required property int index
                        readonly property string key: keyboard.keys[row.index][index]
                        width: (keyboard.spans[key] ?? 1) * keyboard.column - Tokens.space8
                        height: Tokens.dp(56)
                        text: keyboard.label(key)
                        checked: key === "Shift" && keyboard.capital
                        // The host's field keeps the focus while keys are tapped.
                        focusPolicy: Qt.NoFocus
                        autoRepeat: key === "Delete"
                        onClicked: keyboard.press(key)
                        contentItem: InkText {
                            variant: "bodyStrong"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: button.down ? Tokens.paper : Tokens.ink
                            text: button.text
                        }
                        background: Rectangle {
                            color: button.down ? Tokens.ink : button.checked ? Tokens.wash : Tokens.paper
                            border.width: Tokens.hairline
                            border.color: Tokens.rule
                        }
                    }
                }
            }
        }
    }
}

import QtQuick
import Ink.Design

// Verbatim code in Geist Mono inside a hairline box, under its language label.
Item {
    id: code
    required property var block
    required property MarkdownView view
    implicitHeight: frame.height + 2 * Tokens.space8
    Rectangle {
        id: frame
        y: Tokens.space8
        width: code.width
        height: column.implicitHeight
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.rule
        Column {
            id: column
            x: Tokens.space12
            width: frame.width - 2 * Tokens.space12
            topPadding: Tokens.space12
            bottomPadding: Tokens.space12
            spacing: Tokens.space8
            InkText {
                visible: text !== ""
                variant: "label"
                color: Tokens.ink3
                text: code.block.language ?? ""
            }
            Text {
                width: column.width
                color: Tokens.ink
                font: Qt.font({ family: Tokens.type.meta.family, pixelSize: Tokens.font("small").pixelSize })
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: code.block.text
            }
        }
    }
}

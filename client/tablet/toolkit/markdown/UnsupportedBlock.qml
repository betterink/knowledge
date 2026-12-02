import QtQuick
import Ink.Design

// The fallback for unsupported and unknown kinds: a label naming the kind, then the block's raw text.
Item {
    id: unsupported
    required property var block
    required property MarkdownView view
    implicitHeight: column.implicitHeight
    Column {
        id: column
        width: unsupported.width
        topPadding: Tokens.space8
        bottomPadding: Tokens.space8
        spacing: Tokens.space4
        InkText {
            variant: "label"
            color: Tokens.ink3
            text: unsupported.block.kind === "unsupported" ? "Unsupported" : "Unsupported · " + unsupported.block.kind
        }
        Text {
            visible: text !== ""
            width: column.width
            color: Tokens.ink2
            font: Qt.font({ family: Tokens.type.meta.family, pixelSize: Tokens.font("small").pixelSize })
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: unsupported.block.text ?? unsupported.block.raw ?? ""
        }
    }
}

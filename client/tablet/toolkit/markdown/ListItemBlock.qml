import QtQuick
import Ink.Design

// A bullet or number in a 24dp column, indented 24dp per level.
Item {
    id: item
    required property var block
    required property MarkdownView view
    readonly property real indent: item.block.level * Tokens.space24
    implicitHeight: label.implicitHeight
    InkText {
        x: item.indent
        y: label.topPadding
        text: item.block.ordered ? (item.block.number ?? "") + "." : "•"
    }
    InlineLabel {
        id: label
        x: item.indent + Tokens.space24
        width: item.width - x
        topPadding: Tokens.space4 / 2
        bottomPadding: Tokens.space4 / 2
        inlines: item.block.inlines
        frames: item.block.frames ?? []
        view: item.view
    }
}

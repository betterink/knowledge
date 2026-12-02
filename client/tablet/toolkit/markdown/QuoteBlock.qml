pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Child blocks behind a hairline rule at the left.
Item {
    id: quote
    required property var block
    required property MarkdownView view
    implicitHeight: column.implicitHeight
    Rule {
        vertical: true
        y: column.topPadding
        height: column.height - column.topPadding - column.bottomPadding
        color: Tokens.ink2
    }
    Column {
        id: column
        x: Tokens.space16
        width: quote.width - x
        topPadding: Tokens.space8
        bottomPadding: Tokens.space8
        Repeater {
            model: quote.block.children
            BlockLoader {
                required property var modelData
                width: column.width
                block: modelData
                view: quote.view
            }
        }
    }
}

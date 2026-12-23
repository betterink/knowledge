pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// A bordered box: the type as a label, the title, then child blocks. A foldable callout toggles on tap.
Item {
    id: callout
    required property var block
    required property MarkdownView view
    readonly property bool foldable: callout.block.folded === true || callout.block.folded === false
    property bool expanded: callout.block.folded !== true
    implicitHeight: frame.height + 2 * Tokens.space8
    Rectangle {
        id: frame
        y: Tokens.space8
        width: callout.width
        height: column.implicitHeight
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.rule
        Column {
            id: column
            x: Tokens.space12
            width: frame.width - 2 * Tokens.space12
            topPadding: Tokens.space12
            bottomPadding: callout.expanded ? Tokens.space8 : Tokens.space12
            Item {
                width: column.width
                height: header.height
                // Below the title so its links take their taps.
                MouseArea {
                    anchors.fill: parent
                    enabled: callout.foldable
                    onClicked: callout.expanded = !callout.expanded
                }
                Column {
                    id: header
                    width: parent.width - (callout.foldable ? Tokens.iconSize + Tokens.space8 : 0)
                    spacing: Tokens.space4
                    InkText {
                        variant: "label"
                        color: Tokens.ink2
                        text: callout.block.type
                    }
                    InlineLabel {
                        width: header.width
                        visible: callout.block.title.length > 0
                        variant: "documentStrong"
                        inlines: callout.block.title
                        frames: callout.block.titleFrames ?? []
                        view: callout.view
                    }
                }
                Icon {
                    visible: callout.foldable
                    anchors.right: parent.right
                    name: callout.expanded ? "chevron-down" : "chevron-right"
                    color: Tokens.ink3
                }
            }
            Repeater {
                model: callout.expanded ? callout.block.children : []
                BlockLoader {
                    required property var modelData
                    width: column.width
                    block: modelData
                    view: callout.view
                }
            }
        }
    }
}

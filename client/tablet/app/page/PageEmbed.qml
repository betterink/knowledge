pragma ComponentBehavior: Bound
import QtQuick
import Ink.Markdown

// An embed: the drawing it names, else what the view draws for any other.
Item {
    id: embed
    required property var block
    required property MarkdownView view
    required property PageDrawings drawings
    // The page the embed is on.
    required property string host
    // The drawing's file; empty for any other embed.
    required property string path
    // Whether taps go to the drawing.
    required property bool tappable
    required property bool selected
    readonly property string key: embed.host + "#" + embed.block.id
    signal picked()
    signal opened(PageDrawing drawing)
    // Buttons that take the pen from page ink.
    signal noticeMade(Item notice)
    implicitHeight: loader.height
    Loader {
        id: loader
        width: embed.width
        sourceComponent: embed.path ? drawing : other
    }
    Component {
        id: drawing
        DrawingBlock {
            id: drawn
            drawing: embed.drawings.at(embed.path)
            size: embed.block.alias ?? ""
            view: embed.drawings.views[embed.key] ?? null
            tappable: embed.tappable
            selected: embed.selected
            onViewChosen: view => embed.drawings.setView(embed.key, view)
            onPicked: embed.picked()
            onOpened: embed.opened(drawn.drawing)
            Component.onCompleted: embed.noticeMade(drawn.notice)
        }
    }
    Component {
        id: other
        EmbedBlock {
            block: embed.block
            view: embed.view
        }
    }
}

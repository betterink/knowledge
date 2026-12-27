pragma ComponentBehavior: Bound
import QtQuick
import Ink.Markdown

// An embed: the drawing it names, else what the view draws for any other.
Item {
    id: embed
    required property var block
    required property MarkdownView view
    required property PageDrawings drawings
    // The drawing's file; empty for any other embed.
    required property string path
    implicitHeight: loader.height
    Loader {
        id: loader
        width: embed.width
        sourceComponent: embed.path ? drawing : other
    }
    Component {
        id: drawing
        DrawingBlock {
            drawing: embed.drawings.at(embed.path)
            size: embed.block.alias ?? ""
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

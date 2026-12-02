import QtQuick
import Ink.Design

Item {
    id: thematicBreak
    required property var block
    required property MarkdownView view
    implicitHeight: Tokens.space32
    Rule {
        width: thematicBreak.width
        anchors.verticalCenter: thematicBreak.verticalCenter
    }
}

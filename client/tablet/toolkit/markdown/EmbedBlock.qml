import QtQuick
import Ink.Design

// The image the host resolves through view.embedSource, or a placeholder tile naming the embed.
Item {
    id: embed
    required property var block
    required property MarkdownView view
    readonly property string source: embed.view?.embedSource.call(null, embed.block) ?? ""
    readonly property bool shown: image.status === Image.Ready
    implicitHeight: (embed.shown ? image.height : placeholder.height) + 2 * Tokens.space8
    Image {
        id: image
        y: Tokens.space8
        visible: embed.shown
        width: Math.min(embed.width, sourceSize.width)
        height: sourceSize.width > 0 ? width * sourceSize.height / sourceSize.width : 0
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        source: embed.source
    }
    Rectangle {
        id: placeholder
        y: Tokens.space8
        visible: !embed.shown
        width: embed.width
        height: Tokens.dp(48)
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.rule
        Icon {
            id: icon
            x: Tokens.space12
            anchors.verticalCenter: placeholder.verticalCenter
            name: "file"
            color: Tokens.ink2
        }
        InkText {
            anchors.left: icon.right
            anchors.leftMargin: Tokens.space8
            anchors.right: placeholder.right
            anchors.rightMargin: Tokens.space12
            anchors.verticalCenter: placeholder.verticalCenter
            color: Tokens.ink2
            text: embed.block.alias || embed.block.raw
        }
    }
}

import QtQuick
import QtQuick.Window
import Ink.Design
import Ink.Markdown

Window {
    id: window
    width: 900
    height: 1200
    visible: true
    color: Tokens.paper
    title: "Ink · markdown gallery"
    Binding {
        target: Tokens
        property: "scale"
        value: Math.max(0.65, Math.min(window.width, window.height) / 900)
    }
    MarkdownView {
        objectName: "markdown"
        anchors.fill: parent
        embedSource: embed => embed.raw.endsWith(".png") ? "image://gallery/" + embed.raw : ""
        onLinkActivated: (kind, value, start) => console.log("linkActivated", kind, value, start)
    }
}

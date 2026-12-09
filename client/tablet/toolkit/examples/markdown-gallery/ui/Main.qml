import QtQuick
import QtQuick.Window
import Ink.Design
import Ink.Markdown
import Ink.Media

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
        components: ({ embed: embed })
        onLinkActivated: (kind, value, start) => console.log("linkActivated", kind, value, start)
    }
    // Embeds as 720 × 200 frames: .mp4 is unsupported; offline.png has no server.
    Component {
        id: embed
        Item {
            id: slot
            required property var block
            required property MarkdownView view
            readonly property string destination: slot.block.raw.split("|")[0]
            readonly property string extension: slot.destination.split(".").pop()
            implicitHeight: frame.height + 2 * Tokens.space8
            MediaFrame {
                id: frame
                y: Tokens.space8
                width: Math.min(slot.width, frame.implicitWidth)
                mediaWidth: 720
                mediaHeight: 200
                label: slot.block.alias || slot.block.raw
                type: slot.extension.toUpperCase()
                source: slot.extension === "mp4" ? ""
                    : "image://" + (slot.destination === "offline.png" ? "offline" : "media") + "/" + slot.destination
            }
        }
    }
}

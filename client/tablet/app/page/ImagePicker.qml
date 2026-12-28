pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Lists the vault's image files over the app and loads the one that is tapped.
T.Popup {
    id: picker
    required property WorkspaceStore store
    // File nodes as listed when it opened.
    property var images: []
    // The file being loaded, then the last that could not be.
    property var file: null
    readonly property bool failed: picture.status === Image.Error
    // size: in pixels, at most 1024 on the longest side.
    signal chosen(file: var, size: size)

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Tokens.space24, Tokens.dp(640))
    height: Math.min(parent.height - 2 * Tokens.space24, Tokens.dp(720), panel.implicitHeight)
    modal: true
    focus: true
    onAboutToShow: picker.images = picker.store.images()
    onClosed: picker.file = null
    T.Overlay.modal: Rectangle {
        color: Tokens.scrim
    }
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    contentItem: Item {
        id: panel
        readonly property real rowHeight: Tokens.dp(64)
        implicitHeight: list.y + picker.images.length * rowHeight + Tokens.hairline
        InkText {
            id: title
            x: Tokens.space24
            anchors.verticalCenter: cancel.verticalCenter
            variant: "title"
            text: "Insert image"
        }
        Button {
            id: cancel
            x: panel.width - Tokens.space24 - width
            y: Tokens.space16
            text: "Cancel"
            onClicked: picker.close()
        }
        InkText {
            id: note
            x: Tokens.space24
            y: cancel.y + cancel.height + Tokens.space8
            width: panel.width - 2 * Tokens.space24
            color: Tokens.ink2
            text: picker.images.length === 0 ? "No images in this vault"
                : picker.failed ? "Couldn't load " + picker.file.label
                : picker.file ? "Loading " + picker.file.label + "…" : "Newest first"
        }
        ListView {
            id: list
            y: note.y + note.height + Tokens.space12
            width: panel.width
            height: panel.height - y - Tokens.hairline
            model: picker.images
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            boundsMovement: Flickable.StopAtBounds
            pixelAligned: true
            delegate: Rectangle {
                id: row
                required property var modelData
                width: list.width
                height: panel.rowHeight
                color: area.pressed ? Tokens.wash : "transparent"
                Rule {
                    x: Tokens.space24
                    width: row.width - 2 * x
                }
                Image {
                    id: thumbnail
                    x: Tokens.space24
                    anchors.verticalCenter: row.verticalCenter
                    width: Tokens.dp(48)
                    height: width
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    sourceSize: Qt.size(width, height)
                    source: row.modelData.picture
                }
                Column {
                    anchors.left: thumbnail.right
                    anchors.leftMargin: Tokens.space12
                    anchors.right: row.right
                    anchors.rightMargin: Tokens.space24
                    anchors.verticalCenter: row.verticalCenter
                    spacing: Tokens.space4
                    InkText {
                        width: parent.width
                        text: row.modelData.label
                    }
                    InkText {
                        width: parent.width
                        variant: "meta"
                        color: Tokens.ink3
                        text: row.modelData.path
                    }
                }
                MouseArea {
                    id: area
                    anchors.fill: row
                    onClicked: {
                        // Loads again what failed before.
                        picker.file = null
                        picker.file = row.modelData
                    }
                }
            }
        }
        OverflowCue {
            x: Tokens.space24
            anchors.bottom: list.bottom
            width: panel.width - 2 * Tokens.space24
            flickable: list
            count: list.count
            rowHeight: panel.rowHeight
        }
        // Loads what the drawing then shows.
        Image {
            id: picture
            visible: false
            sourceSize: Qt.size(1024, 1024)
            source: picker.file?.picture ?? ""
            onStatusChanged: {
                if (status !== Image.Ready) return
                picker.chosen(picker.file, Qt.size(implicitWidth, implicitHeight))
                picker.close()
            }
        }
    }
}

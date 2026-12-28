pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Shows the items of a library; a tap picks one.
T.Popup {
    id: panel
    required property var items
    readonly property int columns: 3
    readonly property real side: Tokens.dp(120)
    signal picked(item: excalidrawScene)

    width: columns * side + 2 * padding
    height: Math.min(Tokens.dp(560), list.y + Math.max(1, Math.ceil(items.length / columns)) * side + 2 * padding)
    padding: Tokens.space8
    // Keeps the pen off the drawing behind it.
    modal: true
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    contentItem: Item {
        InkText {
            anchors.verticalCenter: close.verticalCenter
            leftPadding: Tokens.space8
            variant: "bodyStrong"
            text: "Library"
        }
        IconButton {
            id: close
            anchors.right: parent.right
            text: "Close"
            icon.name: "x"
            onClicked: panel.close()
        }
        InkText {
            anchors.fill: list
            visible: panel.items.length === 0
            padding: Tokens.space8
            wrapMode: Text.Wrap
            color: Tokens.ink2
            text: "Select shapes, then choose Add to library under Arrange."
        }
        GridView {
            id: list
            y: close.height
            width: parent.width
            height: parent.height - y
            model: panel.items
            cellWidth: panel.side
            cellHeight: panel.side
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            boundsMovement: Flickable.StopAtBounds
            pixelAligned: true
            delegate: T.AbstractButton {
                id: item
                required property excalidrawScene modelData
                required property int index
                width: panel.side
                height: panel.side
                padding: Tokens.space4
                text: "Library item " + (index + 1)
                background: Rectangle {
                    color: item.down ? Tokens.wash : "transparent"
                }
                contentItem: SceneView {
                    scene: item.modelData
                    onWidthChanged: center(Tokens.scale)
                }
                onClicked: {
                    panel.picked(modelData)
                    panel.close()
                }
            }
        }
        OverflowCue {
            anchors.bottom: list.bottom
            width: list.width
            flickable: list
            count: list.count
            columns: panel.columns
            rowHeight: panel.side
            inset: Tokens.space8
        }
    }
}

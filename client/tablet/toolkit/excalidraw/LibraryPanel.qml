pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Shows a library's items to pick, name or remove.
T.Popup {
    id: panel
    // An excalidrawLibrary, or null.
    required property var library
    // The items shown have these in their names.
    property string words
    readonly property var items: panel.library?.matching(panel.words) ?? []
    readonly property int columns: 3
    readonly property real side: Tokens.dp(120)
    signal picked(item: excalidrawScene)
    signal edited(library: excalidrawLibrary)

    width: columns * side + 2 * padding
    height: Math.min(Tokens.dp(560), list.y + Math.max(1, Math.ceil(items.length / columns)) * side + 2 * padding)
    padding: Tokens.space8
    // Keeps the pen off the drawing behind it.
    modal: true
    onClosed: {
        panel.words = ""
        edit.checked = false
    }
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    contentItem: Item {
        InkText {
            anchors.verticalCenter: tools.verticalCenter
            anchors.right: tools.left
            anchors.left: parent.left
            leftPadding: Tokens.space8
            variant: "bodyStrong"
            text: panel.words ? "“" + panel.words + "”" : edit.checked ? "Choose an item to edit" : "Library"
        }
        Row {
            id: tools
            anchors.right: parent.right
            IconButton {
                id: find
                visible: panel.library?.items.length > 0
                text: "Find by name"
                checked: panel.words !== ""
                contentItem: VectorPath {
                    path: "M10.5 4 A6.5 6.5 0 1 0 10.5 17 A6.5 6.5 0 1 0 10.5 4 M15.5 15.5 L20.5 20.5"
                }
                onClicked: {
                    finding.text = panel.words
                    finding.open()
                }
            }
            IconButton {
                id: edit
                visible: find.visible
                text: "Edit items"
                icon.name: "pen-line"
                checkable: true
            }
            IconButton {
                text: "Close"
                icon.name: "x"
                onClicked: panel.close()
            }
        }
        InkText {
            anchors.fill: list
            visible: panel.items.length === 0
            padding: Tokens.space8
            wrapMode: Text.Wrap
            color: Tokens.ink2
            text: panel.words ? "No item has this in its name."
                : "Select shapes, then choose Add to library under Arrange."
        }
        GridView {
            id: list
            y: tools.height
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
                required property excalidrawLibraryItem modelData
                required property int index
                width: panel.side
                height: panel.side
                padding: Tokens.space4
                text: "Library item " + (index + 1)
                background: Rectangle {
                    color: item.down ? Tokens.wash : "transparent"
                }
                contentItem: Item {
                    SceneView {
                        width: parent.width
                        height: parent.height - (name.text ? name.height : 0)
                        scene: item.modelData.scene
                        pictures: panel.library.pictures
                        onWidthChanged: center(Tokens.scale)
                        onHeightChanged: center(Tokens.scale)
                    }
                    InkText {
                        id: name
                        anchors.bottom: parent.bottom
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        variant: "meta"
                        text: item.modelData.name
                    }
                }
                onClicked: {
                    if (edit.checked) {
                        const at = item.mapToItem(list, item.width / 2, item.height / 2)
                        choices.item = item.modelData
                        choices.x = list.x + at.x
                        choices.y = list.y + at.y
                        choices.open()
                    } else {
                        panel.picked(item.modelData.scene)
                        panel.close()
                    }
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
        Menu {
            id: choices
            property excalidrawLibraryItem item
            modal: true
            margins: Tokens.space8
            T.Action {
                text: "Name"
                onTriggered: {
                    naming.text = choices.item.name
                    naming.open()
                }
            }
            T.Action {
                text: "Remove"
                onTriggered: removing.open()
            }
        }
    }
    TextEntry {
        id: finding
        modal: true
        placeholder: "Part of a name"
        onAccepted: text => panel.words = text.trim()
    }
    TextEntry {
        id: naming
        modal: true
        placeholder: "Name"
        onAccepted: text => panel.edited(panel.library.renamed(choices.item.id, text))
    }
    Dialog {
        id: removing
        title: "Remove this item?"
        message: "It leaves the library for good. Drawings keep their copies."
        acceptText: "Remove"
        rejectText: "Cancel"
        onAccepted: panel.edited(panel.library.without(choices.item.id))
    }
}

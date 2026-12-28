pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// The open folder: its path and title, subfolder tiles, then its pages as a list or as covers.
Item {
    id: view
    required property var folder
    required property string layout
    required property var crumbs
    readonly property var folders: view.folder.children.filter(node => node.kind === "folder")
    readonly property var pages: view.folder.children.filter(node => node.kind !== "folder")
    readonly property real gutter: Tokens.space24
    readonly property real cardGap: Tokens.space16
    readonly property real rowHeight: Tokens.dp(48)
    readonly property var bodies: ({ list: list, grid: grid })
    readonly property bool scrolling: (body.item as Pages)?.scroller.moving ?? false
    // Kind name and icon per file format.
    readonly property var kinds: ({
        MARKDOWN: { text: "NOTE", icon: "file-text" },
        EXCALIDRAW: { text: "DRAWING", icon: "pen-tool" },
        EXCALIDRAW_LIBRARY: { text: "LIBRARY", icon: "layout-grid" },
        CANVAS: { text: "CANVAS", icon: "layout-dashboard" },
        BASE: { text: "BASE", icon: "table" },
        PDF: { text: "PDF", icon: "file" },
        EPUB: { text: "EPUB", icon: "file" },
        IMAGE_JPG: { text: "IMAGE", icon: "image" },
        IMAGE_PNG: { text: "IMAGE", icon: "image" },
        IMAGE_GIF: { text: "IMAGE", icon: "image" },
        IMAGE_WEBP: { text: "IMAGE", icon: "image" },
        IMAGE_SVG: { text: "IMAGE", icon: "image" },
        VIDEO_MP4: { text: "VIDEO", icon: "film" },
        VIDEO_MOV: { text: "VIDEO", icon: "film" },
        VIDEO_WEBM: { text: "VIDEO", icon: "film" },
        UNKNOWN: { text: "FILE", icon: "file" }
    })
    signal opened(var node)
    signal folderOpened(string path)
    // NOV 28 this year, NOV 28, 2025 before it.
    function modified(node: var): string {
        const date = new Date(node.modified)
        const format = date.getFullYear() === new Date().getFullYear() ? "MMM dd" : "MMM dd, yyyy"
        return Qt.formatDate(date, format).toUpperCase()
    }

    component Pages: Item {
        required property Flickable scroller
    }
    component FolderTile: Rectangle {
        id: tile
        required property var node
        signal tapped()
        height: Tokens.dp(48)
        color: area.pressed ? Tokens.wash : Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.rule
        Icon {
            id: icon
            x: Tokens.space12
            anchors.verticalCenter: tile.verticalCenter
            name: "folder"
            color: Tokens.ink2
        }
        InkText {
            anchors.left: icon.right
            anchors.leftMargin: Tokens.space8
            anchors.right: count.left
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: tile.verticalCenter
            text: tile.node.label
        }
        InkText {
            id: count
            anchors.right: tile.right
            anchors.rightMargin: Tokens.space12
            anchors.verticalCenter: tile.verticalCenter
            variant: "meta"
            color: Tokens.ink3
            text: "[" + String(tile.node.children.length).padStart(2, "0") + "]"
        }
        MouseArea {
            id: area
            anchors.fill: tile
            onClicked: tile.tapped()
        }
    }

    Loader {
        id: body
        anchors.fill: view
        sourceComponent: view.folder.children.length > 0 ? view.bodies[view.layout] : empty
    }
    Component {
        id: folderHeader
        Item {
            width: view.width
            height: sections.implicitHeight
            Column {
                id: sections
                x: view.gutter
                width: view.width - 2 * view.gutter
                topPadding: Tokens.space8
                bottomPadding: Tokens.space12
                Breadcrumb {
                    // Aligns the first label with the gutter.
                    x: -Tokens.space8
                    width: sections.width + Tokens.space8
                    segments: view.crumbs
                    onActivated: value => view.folderOpened(value)
                }
                InkText {
                    width: sections.width
                    variant: "title"
                    text: view.folder.label
                }
                Column {
                    width: sections.width
                    visible: view.folders.length > 0
                    topPadding: Tokens.space24
                    spacing: Tokens.space12
                    SectionHeading {
                        text: "Folders"
                        count: view.folders.length
                    }
                    Grid {
                        id: tiles
                        readonly property real gap: Tokens.space8
                        readonly property real tileWidth: Math.floor((sections.width - (columns - 1) * gap) / columns)
                        columns: Math.max(1, Math.floor((sections.width + gap) / (Tokens.dp(180) + gap)))
                        columnSpacing: gap
                        rowSpacing: gap
                        Repeater {
                            model: view.folders
                            FolderTile {
                                required property var modelData
                                width: tiles.tileWidth
                                node: modelData
                                onTapped: view.opened(modelData)
                            }
                        }
                    }
                }
                SectionHeading {
                    visible: view.pages.length > 0
                    topPadding: Tokens.space32
                    text: "Pages"
                    count: view.pages.length
                }
            }
        }
    }
    Component {
        id: list
        Pages {
            scroller: listView
            ListView {
                id: listView
                anchors.fill: parent
                model: view.pages
                header: folderHeader
                footer: Item {
                    width: listView.width
                    height: view.gutter
                }
                clip: true
                reuseItems: true
                boundsBehavior: Flickable.StopAtBounds
                boundsMovement: Flickable.StopAtBounds
                pixelAligned: true
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var kind: view.kinds[modelData.format]
                    width: listView.width
                    height: view.rowHeight
                    color: area.pressed ? Tokens.wash : "transparent"
                    Rule {
                        visible: row.index > 0
                        x: view.gutter
                        width: row.width - 2 * view.gutter
                    }
                    Icon {
                        id: icon
                        x: view.gutter
                        anchors.verticalCenter: row.verticalCenter
                        name: row.kind.icon
                        color: Tokens.ink2
                    }
                    InkText {
                        anchors.left: icon.right
                        anchors.leftMargin: Tokens.space12
                        anchors.right: kindLabel.left
                        anchors.rightMargin: Tokens.space16
                        anchors.verticalCenter: row.verticalCenter
                        text: row.modelData.label
                    }
                    InkText {
                        id: kindLabel
                        anchors.right: date.left
                        anchors.rightMargin: Tokens.space16
                        anchors.verticalCenter: row.verticalCenter
                        width: Tokens.dp(64)
                        variant: "meta"
                        color: Tokens.ink3
                        text: row.kind.text
                    }
                    InkText {
                        id: date
                        x: row.width - view.gutter - width
                        anchors.verticalCenter: row.verticalCenter
                        width: Tokens.dp(96)
                        horizontalAlignment: Text.AlignRight
                        variant: "meta"
                        color: Tokens.ink3
                        text: view.modified(row.modelData)
                    }
                    MouseArea {
                        id: area
                        anchors.fill: row
                        onClicked: view.opened(row.modelData)
                    }
                }
            }
            OverflowCue {
                x: view.gutter
                anchors.bottom: parent.bottom
                width: parent.width - 2 * view.gutter
                flickable: listView
                count: listView.count
                rowHeight: view.rowHeight
            }
        }
    }
    Component {
        id: grid
        Pages {
            scroller: covers
            GridView {
                id: covers
                readonly property real span: width - 2 * view.gutter
                readonly property int columns: Math.max(1, Math.floor((span + view.cardGap) / (Tokens.dp(160) + view.cardGap)))
                readonly property real cardWidth: Math.floor((span - (columns - 1) * view.cardGap) / columns)
                readonly property real cardHeight: cardWidth
                anchors.fill: parent
                model: view.pages
                header: folderHeader
                footer: Item {
                    width: covers.width
                    height: view.gutter
                }
                cellWidth: cardWidth + view.cardGap
                cellHeight: cardHeight + Tokens.space8 + Tokens.dp(16) + Tokens.space24
                clip: true
                reuseItems: true
                boundsBehavior: Flickable.StopAtBounds
                boundsMovement: Flickable.StopAtBounds
                pixelAligned: true
                delegate: Item {
                    id: cell
                    required property var modelData
                    width: covers.cellWidth
                    height: covers.cellHeight
                    Rectangle {
                        id: card
                        x: view.gutter
                        y: Tokens.space8
                        width: covers.cardWidth
                        height: covers.cardHeight
                        color: area.pressed ? Tokens.wash : Tokens.paper
                        border.width: Tokens.hairline
                        border.color: Tokens.rule
                        InkText {
                            x: Tokens.space12
                            y: Tokens.space12
                            width: card.width - 2 * Tokens.space12
                            height: kindIcon.y - Tokens.space12 - y
                            variant: "bodyStrong"
                            wrapMode: Text.Wrap
                            text: cell.modelData.label
                        }
                        Icon {
                            id: kindIcon
                            x: Tokens.space12
                            y: card.height - Tokens.space12 - height
                            name: view.kinds[cell.modelData.format].icon
                            color: Tokens.ink2
                        }
                    }
                    InkText {
                        x: view.gutter
                        anchors.top: card.bottom
                        anchors.topMargin: Tokens.space8
                        width: card.width
                        variant: "meta"
                        color: Tokens.ink3
                        text: view.kinds[cell.modelData.format].text + " · " + view.modified(cell.modelData)
                    }
                    MouseArea {
                        id: area
                        anchors.fill: card
                        onClicked: view.opened(cell.modelData)
                    }
                }
            }
            OverflowCue {
                x: view.gutter
                anchors.bottom: parent.bottom
                width: parent.width - 2 * view.gutter
                flickable: covers
                count: covers.count
                columns: covers.columns
                rowHeight: covers.cellHeight
            }
        }
    }
    Component {
        id: empty
        Column {
            spacing: Tokens.space8
            Loader {
                sourceComponent: folderHeader
            }
            InkText {
                x: view.gutter
                color: Tokens.ink3
                text: "Nothing in this folder"
            }
            InkText {
                x: view.gutter
                variant: "meta"
                color: Tokens.ink3
                text: "/" + view.folder.path
            }
        }
    }
}

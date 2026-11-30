pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Text tree of the vault, folders before files, with indent guides. A tap left of a folder's name toggles it.
Flickable {
    id: tree
    required property var root
    required property string selectedPath
    required property var expanded
    readonly property real inset: Tokens.dp(20)
    readonly property real indent: Tokens.dp(16)
    readonly property real rowHeight: Tokens.dp(36)
    readonly property alias count: rowList.count
    signal folderOpened(string path)
    signal fileOpened(var node)
    signal toggled(string path)
    // Visible rows below folder, honouring expanded. A folder's note is reached through the folder.
    function rows(folder: var, depth: int): var {
        let result = []
        for (const child of folder.children.filter(node => node.kind === "folder")) {
            result.push({ node: child, depth: depth })
            if (tree.expanded[child.path]) result = result.concat(tree.rows(child, depth + 1))
        }
        const files = folder.children.filter(node => node.kind !== "folder" && node.path !== folder.note?.path)
        return result.concat(files.map(node => ({ node: node, depth: depth })))
    }
    contentHeight: column.height
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    pixelAligned: true
    Column {
        id: column
        width: tree.width
        Repeater {
            id: rowList
            model: tree.rows(tree.root, 0)
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property var node: modelData.node
                readonly property bool folder: node.kind === "folder"
                readonly property bool current: folder && node.path === tree.selectedPath
                readonly property real textX: tree.inset + (modelData.depth + 1) * tree.indent + Tokens.space4
                width: column.width
                height: tree.rowHeight
                color: current || open.pressed ? Tokens.wash : "transparent"
                Repeater {
                    model: row.modelData.depth
                    Rule {
                        required property int index
                        vertical: true
                        x: Math.round(tree.inset + (index + 0.5) * tree.indent)
                        height: row.height
                    }
                }
                Icon {
                    visible: row.folder
                    x: Math.round(tree.inset + row.modelData.depth * tree.indent + (tree.indent - width) / 2)
                    anchors.verticalCenter: row.verticalCenter
                    size: Math.round(Tokens.dp(14))
                    name: tree.expanded[row.node.path] ? "chevron-down" : "chevron-right"
                    color: Tokens.ink3
                }
                InkText {
                    id: label
                    x: row.textX
                    width: mark.x - Tokens.space8 - x
                    anchors.verticalCenter: row.verticalCenter
                    variant: row.current ? "navStrong" : "nav"
                    text: row.node.label
                }
                Rectangle {
                    visible: row.folder && row.node.note !== undefined
                    x: label.x
                    y: Math.round(label.y + label.baselineOffset + Tokens.dp(3))
                    width: Math.min(label.paintedWidth, label.width)
                    height: Tokens.hairline
                    color: Tokens.rule
                }
                LocationMark {
                    id: mark
                    visible: row.current
                    x: row.width - Tokens.space12 - width
                    anchors.verticalCenter: row.verticalCenter
                }
                MouseArea {
                    id: open
                    anchors.fill: row
                    onClicked: mouse => {
                        if (row.folder && mouse.x < row.textX) {
                            tree.toggled(row.node.path)
                            return
                        }
                        if (row.folder) tree.folderOpened(row.node.path)
                        const file = row.folder ? row.node.note : row.node
                        if (file) tree.fileOpened(file)
                    }
                }
            }
        }
    }
}

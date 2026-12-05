pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Vault explorer: the sidebar tree beside the open folder or pages.
Item {
    id: screen
    required property WorkspaceStore store
    required property WorkareaState workarea
    property string folderPath: ""
    property var expanded: Object.create(null)
    property string layout: "list"
    readonly property var folder: screen.store.folders[screen.folderPath] ?? screen.store.root
    readonly property string vaultName: screen.store.name || "Vault"
    readonly property real barHeight: Tokens.headerHeight
    readonly property real treeWidth: screen.width > screen.height ? Tokens.landscapeTreeWidth : Tokens.portraitTreeWidth
    readonly property alias pane: pane
    readonly property var crumbs: breadcrumbs(screen.folderPath)
    signal fileOpened(var node)
    signal folderOpened(string path)
    signal rotateRequested()
    signal aboutRequested()
    signal exitRequested()
    function breadcrumbs(path: string): var {
        const parts = path === "" ? [] : path.split("/")
        return [{ text: screen.vaultName, value: "" }].concat(parts.map((part, i) => ({
            text: part,
            value: parts.slice(0, i + 1).join("/")
        })))
    }
    onFolderPathChanged: reveal(screen.folderPath)
    function reveal(path: string) {
        const chain = Object.create(null)
        const parts = path === "" ? [] : path.split("/")
        for (let i = 1; i <= parts.length; ++i) chain[parts.slice(0, i).join("/")] = true
        screen.expanded = Object.assign(Object.create(null), screen.expanded, chain)
    }
    // Expands or collapses path in the tree.
    function toggle(path: string) {
        screen.expanded = Object.assign(Object.create(null), screen.expanded, { [path]: !screen.expanded[path] })
    }
    VaultSidebar {
        id: sidebar
        visible: screen.workarea.treeOpen
        width: screen.treeWidth
        height: screen.height
        store: screen.store
        vaultName: screen.vaultName
        selectedPath: screen.folder.path
        expanded: screen.expanded
        barHeight: screen.barHeight
        onFolderOpened: path => screen.folderOpened(path)
        onFileOpened: node => screen.fileOpened(node)
        onToggled: path => screen.toggle(path)
        onRotateRequested: screen.rotateRequested()
        onAboutRequested: screen.aboutRequested()
        onExitRequested: screen.exitRequested()
    }
    Rule {
        id: divider
        vertical: true
        visible: sidebar.visible
        x: sidebar.visible ? sidebar.width : 0
        height: screen.height
    }
    Rule {
        id: barRule
        y: screen.barHeight
        width: screen.width
    }
    Item {
        id: toolbar
        anchors.left: screen.left
        anchors.leftMargin: sidebar.visible ? sidebar.width + divider.width : 0
        anchors.right: screen.right
        height: screen.barHeight
        IconButton {
            x: (Tokens.railWidth - width) / 2
            anchors.verticalCenter: toolbar.verticalCenter
            text: "Files"
            icon.name: "panel-left"
            checked: screen.workarea.treeOpen
            onClicked: screen.workarea.toggleTree()
        }
        IconButton {
            id: more
            visible: !sidebar.visible
            anchors.right: layoutControl.left
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: toolbar.verticalCenter
            text: "More"
            icon.name: "more-horizontal"
            onClicked: folderMenu.open()
            Menu {
                id: folderMenu
                x: more.width - width
                y: more.height
                T.Action {
                    text: "Refresh"
                    onTriggered: screen.store.refresh()
                }
                T.Action {
                    text: "Rotate"
                    onTriggered: screen.rotateRequested()
                }
                T.Action {
                    text: "About"
                    onTriggered: screen.aboutRequested()
                }
                T.Action {
                    text: "Exit"
                    onTriggered: screen.exitRequested()
                }
            }
        }
        SegmentedControl {
            id: layoutControl
            anchors.right: toolbar.right
            anchors.rightMargin: Tokens.space16
            anchors.verticalCenter: toolbar.verticalCenter
            value: screen.layout
            options: [
                { value: "list", icon: "layout-list", text: "List" },
                { value: "grid", icon: "layout-grid", text: "Grid" }
            ]
            onActivated: value => screen.layout = value
        }
    }
    FolderView {
        id: folderView
        anchors.left: screen.left
        anchors.leftMargin: sidebar.visible ? sidebar.width + divider.width : 0
        anchors.right: screen.right
        anchors.top: barRule.bottom
        anchors.bottom: screen.bottom
        folder: screen.folder
        layout: screen.layout
        crumbs: screen.crumbs
        onFolderOpened: path => screen.folderOpened(path)
        onOpened: node => {
            if (node.kind === "folder") screen.folderOpened(node.path)
            else screen.fileOpened(node)
        }
    }
    Item {
        id: pane
        anchors.left: screen.left
        anchors.leftMargin: sidebar.visible ? sidebar.width + divider.width : 0
        anchors.right: screen.right
        anchors.top: screen.top
        anchors.bottom: screen.bottom
    }
    RegistrationTick {
        visible: sidebar.visible
        x: divider.x - arm
        y: barRule.y - arm
    }
    RegistrationTick {
        visible: sidebar.visible
        x: divider.x - arm
        y: sidebar.footerTop - arm
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// Vault explorer: the sidebar tree beside the open folder or pages.
Item {
    id: screen
    required property WorkspaceStore store
    property string folderPath: ""
    property var expanded: Object.create(null)
    property string layout: "list"
    // Pages fill the right pane over the toolbar and folder.
    default property alias content: pane.data
    property bool pageOpen: false
    readonly property var folder: screen.store.folders[screen.folderPath] ?? screen.store.root
    readonly property string vaultName: screen.store.name || "Vault"
    readonly property real barHeight: Tokens.dp(56)
    readonly property alias pane: pane
    readonly property var crumbs: {
        const parts = screen.folder.path === "" ? [] : screen.folder.path.split("/")
        return [{ text: screen.vaultName, value: "" }].concat(parts.map((part, i) => ({
            text: part,
            value: parts.slice(0, i + 1).join("/")
        })))
    }
    signal fileOpened(var node)
    signal folderOpened()
    signal rotateRequested()
    signal aboutRequested()
    signal exitRequested()
    // Opens path and expands it and its ancestors in the tree.
    function open(path: string) {
        const chain = Object.create(null)
        const parts = path.split("/")
        for (let i = 1; i <= parts.length; ++i) chain[parts.slice(0, i).join("/")] = true
        screen.expanded = Object.assign(Object.create(null), screen.expanded, chain)
        screen.folderPath = path
        screen.folderOpened()
    }
    VaultSidebar {
        id: sidebar
        width: Tokens.dp(screen.width > screen.height ? 300 : 260)
        height: screen.height
        store: screen.store
        vaultName: screen.vaultName
        selectedPath: screen.folder.path
        expanded: screen.expanded
        barHeight: screen.barHeight
        onFolderOpened: path => screen.open(path)
        onFileOpened: node => screen.fileOpened(node)
        onToggled: path => {
            screen.expanded = Object.assign(Object.create(null), screen.expanded, { [path]: !screen.expanded[path] })
        }
        onRotateRequested: screen.rotateRequested()
        onAboutRequested: screen.aboutRequested()
        onExitRequested: screen.exitRequested()
    }
    Rule {
        id: divider
        vertical: true
        x: sidebar.width
        height: screen.height
    }
    Rule {
        id: barRule
        y: screen.barHeight
        width: screen.width
    }
    Item {
        id: toolbar
        anchors.left: divider.right
        anchors.right: screen.right
        height: screen.barHeight
        visible: !screen.pageOpen
        SegmentedControl {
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
        anchors.left: divider.right
        anchors.right: screen.right
        anchors.top: barRule.bottom
        anchors.bottom: screen.bottom
        visible: !screen.pageOpen
        folder: screen.folder
        layout: screen.layout
        crumbs: screen.crumbs
        onFolderOpened: path => screen.open(path)
        onOpened: node => {
            if (node.kind === "folder") screen.open(node.path)
            else screen.fileOpened(node)
        }
    }
    Item {
        id: pane
        anchors.left: divider.right
        anchors.right: screen.right
        anchors.top: screen.top
        anchors.bottom: screen.bottom
    }
    RegistrationTick {
        x: divider.x - arm
        y: barRule.y - arm
    }
    RegistrationTick {
        x: divider.x - arm
        y: sidebar.footerTop - arm
    }
}

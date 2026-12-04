pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Open-page shell: tool rail, page pane, tree and context panels.
Item {
    id: screen
    required property WorkspaceScreen workspace
    readonly property WorkareaState workarea: WorkareaState {
        landscape: screen.width > screen.height
    }
    // Pages fill the pane between the rail and docked panels.
    default property alias content: pane.data
    readonly property alias pane: pane
    signal fileOpened(var node)
    signal rotateRequested()
    signal aboutRequested()
    signal exitRequested()

    // Paper side panel, ruled on the edge facing the page.
    component Panel: Rectangle {
        id: panel
        required property int mode
        property bool leftEdge: false
        visible: mode !== WorkareaState.PanelMode.Hidden
        z: mode === WorkareaState.PanelMode.Overlay ? 2 : 0
        height: screen.height
        color: Tokens.paper
        Rule {
            z: 1
            vertical: true
            x: panel.leftEdge ? 0 : panel.width - width
            height: panel.height
            color: panel.mode === WorkareaState.PanelMode.Overlay ? Tokens.ink : Tokens.rule
        }
    }

    Rectangle {
        id: rail
        x: tree.visible ? tree.width : 0
        z: 3
        color: Tokens.paper
        width: Tokens.railWidth
        height: screen.height
        Column {
            anchors.horizontalCenter: rail.horizontalCenter
            y: Tokens.space12
            spacing: Tokens.space8
            IconButton {
                text: "Files"
                icon.name: "panel-left"
                checked: screen.workarea.treeOpen
                onClicked: screen.workarea.toggleTree()
            }
            Item {
                width: Tokens.target
                height: Tokens.space16
            }
            IconButton {
                text: "Pen"
                icon.name: "pen-line"
                checked: screen.workarea.tool === WorkareaState.Tool.Pen
                onClicked: screen.workarea.tool = WorkareaState.Tool.Pen
            }
            IconButton {
                text: "Select"
                icon.name: "square-dashed"
                checked: screen.workarea.tool === WorkareaState.Tool.Select
                onClicked: screen.workarea.tool = WorkareaState.Tool.Select
            }
        }
        LocationMark {
            readonly property int sync: screen.workspace.store.syncState
            anchors.horizontalCenter: rail.horizontalCenter
            anchors.bottom: more.top
            anchors.bottomMargin: Tokens.space8 + Tokens.space12
            visible: sync === WorkspaceStore.SyncState.Synced || sync === WorkspaceStore.SyncState.Offline
            hollow: sync === WorkspaceStore.SyncState.Offline
        }
        IconButton {
            id: more
            anchors.horizontalCenter: rail.horizontalCenter
            anchors.bottom: rail.bottom
            anchors.bottomMargin: Tokens.space12
            text: "More"
            icon.name: "more-horizontal"
            onClicked: menu.open()
            Menu {
                id: menu
                x: more.width + Tokens.space8
                y: more.height - height
                T.Action {
                    text: "Refresh"
                    onTriggered: screen.workspace.store.refresh()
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
        Rule {
            vertical: true
            x: rail.width - width
            height: rail.height
        }
    }
    Item {
        id: pane
        x: rail.width + (tree.mode === WorkareaState.PanelMode.Docked ? tree.width : 0)
        width: (context.mode === WorkareaState.PanelMode.Docked ? context.x : screen.width) - x
        height: screen.height
    }
    // Covers the page and any docked panel.
    Rectangle {
        x: tree.mode === WorkareaState.PanelMode.Hidden ? rail.width : 0
        z: 1
        width: screen.width - x
        height: screen.height
        visible: screen.workarea.scrim
        color: Tokens.scrim
        MouseArea {
            anchors.fill: parent
            onClicked: screen.workarea.closeOverlays()
        }
    }
    Panel {
        id: tree
        mode: screen.workarea.treeMode
        width: screen.workspace.treeWidth
        VaultSidebar {
            width: tree.width
            height: tree.height
            store: screen.workspace.store
            vaultName: screen.workspace.vaultName
            selectedPath: screen.workspace.folder.path
            expanded: screen.workspace.expanded
            barHeight: screen.workspace.barHeight
            onFolderOpened: path => {
                screen.workarea.fileChosen()
                screen.workspace.folderOpened(path)
            }
            onFileOpened: node => {
                screen.workarea.fileChosen()
                screen.fileOpened(node)
            }
            onToggled: path => screen.workspace.toggle(path)
            onRotateRequested: screen.rotateRequested()
            onAboutRequested: screen.aboutRequested()
            onExitRequested: screen.exitRequested()
        }
        Rule {
            y: screen.workspace.barHeight
            width: tree.width
        }
    }
    Panel {
        id: context
        mode: screen.workarea.contextMode
        leftEdge: true
        x: screen.width - width
        width: mode === WorkareaState.PanelMode.Overlay ? Tokens.contextOverlayWidth : Tokens.contextDockedWidth
        IconButton {
            x: context.width - width - Tokens.space4
            y: (Tokens.headerHeight - height) / 2
            text: "Close panel"
            icon.name: "x"
            onClicked: screen.workarea.toggleContext()
        }
        Rule {
            y: Tokens.headerHeight
            width: context.width
        }
    }
}

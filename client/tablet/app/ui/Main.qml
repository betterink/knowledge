pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import Ink.Design
import Ink.Query
import "qrc:/toolkit" as Toolkit

Window {
    id: window
    required property WorkspaceStore workspaceStore
    required property QueryClient queryClient
    required property string server
    required property bool fullscreen
    // Pages stack in the workarea pane; fresh clears it first.
    function openFile(node: var, fresh: bool) {
        if (node.format !== "MARKDOWN") {
            toast.show("This file can't be opened on the tablet yet.", null)
            return
        }
        if (fresh) pages.clear()
        pages.append({ path: node.path, label: node.label })
    }
    width: fullscreen ? Screen.width : 900
    height: fullscreen ? Screen.height : 1200
    visible: true
    color: Tokens.paper
    title: "knowledge"
    Binding {
        target: Tokens
        property: "scale"
        value: Math.max(0.65, Math.min(surface.width, surface.height) / 900)
    }
    Toolkit.RotatedSurface {
        id: surface
        WorkspaceScreen {
            id: workspaceScreen
            anchors.fill: parent
            visible: pages.count === 0
            store: window.workspaceStore
            onFileOpened: node => window.openFile(node, true)
            onFolderOpened: pages.clear()
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
        }
        WorkareaScreen {
            id: workareaScreen
            anchors.fill: parent
            visible: pages.count > 0
            workspace: workspaceScreen
            onFileOpened: node => window.openFile(node, true)
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
            Repeater {
                model: ListModel {
                    id: pages
                }
                PageScreen {
                    required property int index
                    anchors.fill: parent
                    visible: index === pages.count - 1
                    store: window.workspaceStore
                    client: window.queryClient
                    workarea: workareaScreen.workarea
                    server: window.server
                    onPageOpened: node => window.openFile(node, false)
                }
            }
        }
    }
    Dialog {
        id: aboutDialog
        title: "knowledge"
        message: "Your Obsidian vault on the reMarkable Paper Pro."
    }
    Dialog {
        id: exitDialog
        title: "Exit knowledge?"
        message: "The tablet returns to its home screen."
        acceptText: "Exit"
        rejectText: "Cancel"
        onAccepted: Qt.quit()
    }
    T.Action {
        id: retry
        text: "Retry"
        onTriggered: window.workspaceStore.refresh()
    }
    Toast {
        id: toast
        parent: pages.count > 0 ? workareaScreen.pane : workspaceScreen.pane
    }
    Connections {
        target: window.workspaceStore
        function onRefreshFailed() {
            const saved = window.workspaceStore.syncState === WorkspaceStore.SyncState.Offline
            toast.show(saved ? "Couldn't reach the server. Showing the saved copy." : "Couldn't reach the server.",
                       retry)
        }
    }
}

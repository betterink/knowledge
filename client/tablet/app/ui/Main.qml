import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import Ink.Design
import "qrc:/toolkit" as Toolkit

Window {
    id: window
    required property WorkspaceStore workspaceStore
    required property bool fullscreen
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
            id: workspace
            anchors.fill: parent
            store: window.workspaceStore
            onFileOpened: toast.show("Pages can't be opened on the tablet yet.", null)
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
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
        parent: workspace.pane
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

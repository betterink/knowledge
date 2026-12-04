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
    // The shown entry of pages; Back and Forward move it.
    property int current: -1
    // The shown entry's page; null with none.
    readonly property PageScreen page: pageScreens.itemAt(window.current) as PageScreen
    // Opens a page after the current one, dropping forward pages.
    function openFile(node: var) {
        if (node.format !== "MARKDOWN") {
            toast.show("This file can't be opened on the tablet yet.", null)
            return
        }
        if (window.current >= 0 && pages.get(window.current).path === node.path) return
        if (pages.count > window.current + 1) pages.remove(window.current + 1, pages.count - window.current - 1)
        pages.append({ path: node.path, label: node.label })
        window.current = pages.count - 1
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
            onFileOpened: node => window.openFile(node)
            onFolderOpened: {
                pages.clear()
                window.current = -1
            }
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
        }
        WorkareaScreen {
            id: workareaScreen
            anchors.fill: parent
            visible: pages.count > 0
            workspace: workspaceScreen
            path: window.page?.path ?? ""
            blocks: window.page?.blocks ?? []
            onFileOpened: node => window.openFile(node)
            onHeadingChosen: heading => window.page.scrollTo(heading)
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
            Repeater {
                id: pageScreens
                model: ListModel {
                    id: pages
                }
                PageScreen {
                    required property int index
                    anchors.fill: parent
                    visible: index === window.current
                    canGoBack: index > 0
                    canGoForward: index < pages.count - 1
                    store: window.workspaceStore
                    client: window.queryClient
                    workarea: workareaScreen.workarea
                    server: window.server
                    onPageOpened: node => window.openFile(node)
                    onBackRequested: window.current--
                    onForwardRequested: window.current++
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

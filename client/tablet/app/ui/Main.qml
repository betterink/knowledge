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
    readonly property int historyLimit: 20
    property int current: 0
    readonly property var destination: current < history.count ? history.get(current) : undefined
    readonly property bool noteOpen: destination?.kind === "note"
    readonly property string folderPath: {
        const path = destination?.path ?? ""
        return noteOpen ? path.slice(0, Math.max(0, path.lastIndexOf("/"))) : path
    }
    property PageScreen page: null
    function openDestination(kind: string, path: string, label: string) {
        if (window.destination?.kind === kind && window.destination.path === path) return
        const next = window.current + 1
        if (history.count > next) history.remove(next, history.count - next)
        history.append({ kind: kind, path: path, entryLabel: label })
        if (history.count > window.historyLimit) history.remove(0)
        window.current = history.count - 1
    }
    function openFile(node: var) {
        if (node.format !== "MARKDOWN") {
            toast.show("This file can't be opened on the tablet yet.", null)
            return
        }
        window.openDestination("note", node.path, node.label)
    }
    function openFolder(path: string) {
        if (path !== "" && !window.workspaceStore.folders[path]) return
        workspaceScreen.reveal(path)
        window.openDestination("folder", path, "")
    }
    function reconcileHistory() {
        const folders = window.workspaceStore.folders
        let next = window.current
        for (let i = history.count - 1; i >= 0; --i) {
            const entry = history.get(i)
            const exists = entry.kind === "folder"
                ? entry.path === "" || !!folders[entry.path]
                : window.workspaceStore.file(entry.path).format === "MARKDOWN"
            if (exists) continue
            history.remove(i)
            if (i <= window.current) --next
        }
        if (history.count === 0) history.append({ kind: "folder", path: "", entryLabel: "" })
        next = Math.max(0, next)
        for (let i = history.count - 1; i > 0; --i) {
            const left = history.get(i - 1)
            const right = history.get(i)
            if (left.kind !== right.kind || left.path !== right.path) continue
            const duplicate = i === next ? i - 1 : i
            history.remove(duplicate)
            if (duplicate < next) --next
        }
        window.current = next
    }
    ListModel {
        id: history
        ListElement { kind: "folder"; path: ""; entryLabel: "" }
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
    FileInkStates { id: inkStates }
    WorkareaState {
        id: panels
        landscape: surface.landscape
    }
    Toolkit.RotatedSurface {
        id: surface
        WorkspaceScreen {
            id: workspaceScreen
            anchors.fill: parent
            visible: !window.noteOpen
            folderPath: window.folderPath
            store: window.workspaceStore
            workarea: panels
            onFileOpened: node => window.openFile(node)
            onFolderOpened: path => window.openFolder(path)
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
        }
        WorkareaScreen {
            id: workareaScreen
            anchors.fill: parent
            visible: window.noteOpen
            workspace: workspaceScreen
            path: window.page?.path ?? ""
            blocks: window.page?.blocks ?? []
            workarea: panels
            onFileOpened: node => window.openFile(node)
            onHeadingChosen: heading => window.page?.scrollTo(heading)
            onRotateRequested: surface.rotate()
            onAboutRequested: aboutDialog.open()
            onExitRequested: exitDialog.open()
            Repeater {
                model: history
                Loader {
                    id: entry
                    required property int index
                    required property string kind
                    required property string path
                    required property string entryLabel
                    anchors.fill: parent
                    active: kind === "note"
                    visible: index === window.current
                    Binding {
                        window.page: entry.item as PageScreen
                        when: entry.index === window.current
                        restoreMode: Binding.RestoreNone
                    }
                    sourceComponent: PageScreen {
                        path: entry.path
                        label: entry.entryLabel
                        crumbs: workspaceScreen.breadcrumbs(path.slice(0, Math.max(0, path.lastIndexOf("/"))))
                            .concat([{ text: label, value: path }])
                        historyInset: arrows.width
                        store: window.workspaceStore
                        client: window.queryClient
                        workarea: panels
                        fileInkStates: inkStates
                        server: window.server
                        onPageOpened: node => window.openFile(node)
                        onFolderOpened: path => window.openFolder(path)
                    }
                }
            }
        }
        Row {
            id: arrows
            parent: window.noteOpen ? workareaScreen : workspaceScreen
            enabled: !window.noteOpen || !panels.scrim
            x: window.noteOpen ? workareaScreen.pane.x
                : (panels.treeOpen ? workspaceScreen.treeWidth : 0) + Tokens.railWidth
            y: (workspaceScreen.barHeight - height) / 2
            IconButton {
                text: "Back"
                icon.name: "arrow-left"
                enabled: window.current > 0
                icon.color: enabled ? Tokens.ink : Tokens.ink3
                onClicked: --window.current
            }
            IconButton {
                text: "Forward"
                icon.name: "arrow-right"
                enabled: window.current < history.count - 1
                icon.color: enabled ? Tokens.ink : Tokens.ink3
                onClicked: ++window.current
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
        parent: window.noteOpen ? workareaScreen.pane : workspaceScreen.pane
    }
    Connections {
        target: window.workspaceStore
        function onChanged() { window.reconcileHistory() }
        function onRefreshFailed() {
            const saved = window.workspaceStore.syncState === WorkspaceStore.SyncState.Offline
            toast.show(saved ? "Couldn't reach the server. Showing the saved copy." : "Couldn't reach the server.",
                       retry)
        }
    }
}

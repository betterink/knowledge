pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Window
import Ink.Design
import Ink.Excalidraw
import Ink.Query
import "qrc:/toolkit" as Toolkit

Window {
    id: window
    required property WorkspaceStore workspaceStore
    required property QueryClient queryClient
    required property FileInkStates fileInkStates
    required property ConflictStore conflictStore
    required property DrawingStore drawingStore
    required property LibraryStore libraryStore
    required property string server
    required property bool fullscreen
    required property DisplayControl displayControl
    // The drawing last opened in the workspace.
    property PageDrawing editing: null
    // The display holds its fast pen mode while a page or a drawing takes ink.
    readonly property bool inking: drawingWorkspace.active || (noteOpen && panels.tool !== WorkareaState.Tool.Pointer)
    onInkingChanged: displayControl.setCanvasActive(inking)
    readonly property bool scrolling: (page?.scrolling ?? false) || workspaceScreen.scrolling || workareaScreen.scrolling
    onScrollingChanged: displayControl.setMotionActive(scrolling)
    readonly property bool drawing: page?.drawing ?? false
    onDrawingChanged: displayControl.setInkActive(drawing)
    readonly property bool noteOpen: history.kind === NavigationHistory.Note
    readonly property string folderPath: noteOpen
        ? history.path.slice(0, Math.max(0, history.path.lastIndexOf("/"))) : history.path
    property PageScreen page: null
    function openFile(node: var) {
        if (node.format !== "MARKDOWN") {
            toast.show("This file can't be opened on the tablet yet.", null)
            return
        }
        history.open(NavigationHistory.Note, node.path, node.label)
    }
    function openFolder(path: string) {
        if (path !== "" && !window.workspaceStore.folders[path]) return
        workspaceScreen.reveal(path)
        history.open(NavigationHistory.Folder, path, "")
    }
    function openDrawing(drawing: PageDrawing) {
        window.editing = drawing
        drawingWorkspace.active = true
    }
    function closeDrawing() {
        pageDrawings.refit(window.editing)
        drawingWorkspace.active = false
    }
    // Opens the file a shape links to; a web address is only shown.
    function openLink(link: string) {
        const scheme = /^[a-z][a-z0-9+.-]*:/i.exec(link)?.[0].toLowerCase()
        if (scheme === "http:" || scheme === "https:") {
            webLink.message = link
            webLink.open()
            return
        }
        if (scheme) {
            toast.show("This kind of link can't be opened.", null)
            return
        }
        const raw = /^\[\[(.+)\]\]$/.exec(link)?.[1] ?? ""
        const destination = (raw || link).split("|")[0]
        const path = destination.split("#")[0]
        const store = window.workspaceStore
        // Core resolves a wikilink only once the drawing is saved.
        const node = [store.linkTarget(window.editing.path, raw), store.file(path), store.file(path + ".md")]
            .find(file => file.path)
        if (!node) {
            toast.show("Couldn't find " + destination + ".", null)
            return
        }
        if (node.format === "MARKDOWN") window.closeDrawing()
        window.openFile(node)
    }
    Connections {
        target: window.editing
        function onLost() { drawingWorkspace.active = false }
    }
    function exists(kind: int, path: string): bool {
        return kind === NavigationHistory.Folder
            ? path === "" || !!window.workspaceStore.folders[path]
            : window.workspaceStore.file(path).format === "MARKDOWN"
    }
    NavigationHistory { id: history }
    PageDrawings {
        id: pageDrawings
        client: window.queryClient
        saves: window.drawingStore
        workspace: window.workspaceStore
    }
    width: fullscreen ? Screen.width : 900
    height: fullscreen ? Screen.height : 1200
    visible: true
    color: Tokens.paper
    // Each is a quarter turn clockwise from the next.
    readonly property list<int> orientations: [Qt.PortraitOrientation, Qt.LandscapeOrientation,
        Qt.InvertedPortraitOrientation, Qt.InvertedLandscapeOrientation]
    contentOrientation: orientations[
        (orientations.indexOf(Screen.primaryOrientation) + 4 - surface.quarterTurns) % 4]
    Binding {
        target: Tokens
        property: "scale"
        value: Math.max(0.65, Math.min(surface.width, surface.height) / 900)
    }
    WorkareaState {
        id: panels
        landscape: surface.landscape
    }
    DeviceOrientation {
        onQuarterTurnsChanged: surface.quarterTurns = quarterTurns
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
            onExitRequested: exitDialog.open()
        }
        WorkareaScreen {
            id: workareaScreen
            anchors.fill: parent
            // Hidden pages take no ink.
            visible: window.noteOpen && !drawingWorkspace.active
            workspace: workspaceScreen
            client: window.queryClient
            conflictStore: window.conflictStore
            path: window.page?.path ?? ""
            blocks: window.page?.blocks ?? []
            convertible: window.page?.conversion.count ?? 0
            inkStore: window.page?.inkStore ?? null
            held: window.page?.held ?? ({})
            queue: window.page?.queue ?? []
            drawing: window.page?.drawing ?? false
            workarea: panels
            onFileOpened: node => window.openFile(node)
            onHeadingChosen: heading => window.page?.scrollTo(heading)
            onEditChosen: id => {
                // A palm here during a stroke does nothing.
                if (!window.drawing) window.page?.show(id)
            }
            onConvertRequested: window.page?.conversion.convert()
            onReviewRequested: window.page?.review()
            onRotateRequested: surface.rotate()
            onExitRequested: exitDialog.open()
            Repeater {
                model: history
                Loader {
                    id: entry
                    required property int index
                    required property int kind
                    required property string path
                    required property string entryLabel
                    anchors.fill: parent
                    active: kind === NavigationHistory.Note
                    visible: index === history.current
                    sourceComponent: PageScreen {
                        id: page
                        Binding {
                            window.page: page
                            when: entry.index === history.current
                            restoreMode: Binding.RestoreNone
                        }
                        path: entry.path
                        label: entry.entryLabel
                        crumbs: workspaceScreen.breadcrumbs(path.slice(0, Math.max(0, path.lastIndexOf("/"))))
                            .concat([{ text: label, value: path }])
                        historyInset: arrows.width
                        store: window.workspaceStore
                        client: window.queryClient
                        workarea: panels
                        fileInkStates: window.fileInkStates
                        drawings: pageDrawings
                        server: window.server
                        onPageOpened: node => window.openFile(node)
                        onFolderOpened: path => window.openFolder(path)
                        onDrawingOpened: drawing => window.openDrawing(drawing)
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
                enabled: history.canGoBack
                icon.color: enabled ? Tokens.ink : Tokens.ink3
                onClicked: history.back()
            }
            IconButton {
                text: "Forward"
                icon.name: "arrow-right"
                enabled: history.canGoForward
                icon.color: enabled ? Tokens.ink : Tokens.ink3
                onClicked: history.forward()
            }
        }
        // Loaded late, so its pen comes before TabletNavigation's.
        Loader {
            id: drawingWorkspace
            anchors.fill: parent
            active: false
            sourceComponent: Workspace {
                id: editor
                store: window.editing.store
                pictures: loaded.pictures
                library: window.libraryStore.library?.shownWith(shapes.pictures) ?? null
                onLibraryEdited: library => window.libraryStore.save(library, window.editing.files)
                onClosed: window.closeDrawing()
                onLinkWanted: link => window.openLink(link)
                onImageWanted: at => {
                    picker.at = at
                    picker.open()
                }
                ImagePicker {
                    id: picker
                    // Where the image goes, in the scene.
                    property point at
                    store: window.workspaceStore
                    onChosen: (file, size) => window.editing.addImage(file, at, size, editor.nextStyle.opacity)
                }
                DrawingPictures {
                    id: loaded
                    images: window.editing.images
                }
                DrawingPictures {
                    id: shapes
                    images: window.libraryStore.images
                }
            }
        }
    }
    Dialog {
        id: exitDialog
        title: "Exit?"
        message: "The tablet returns to its home screen."
        acceptText: "Exit"
        rejectText: "Cancel"
        onAccepted: Qt.quit()
    }
    Dialog {
        id: webLink
        title: "Open this link on another device"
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
    T.Action {
        id: resave
        text: "Retry"
        onTriggered: window.fileInkStates.resave()
    }
    Toast {
        id: unsavedToast
        // Stays until the ink is saved.
        duration: 0x7fffffff
        parent: toast.parent
    }
    DeletedDrawings {
        saves: window.drawingStore
        parent: toast.parent
        // Above the notice about ink.
        y: parent.height - height - Tokens.space32 - (unsavedToast.visible ? unsavedToast.height + Tokens.space8 : 0)
    }
    Connections {
        target: window.fileInkStates
        function onSavesSettled() {
            // Retry closes the toast after it has run.
            if (window.fileInkStates.unsaved)
                Qt.callLater(unsavedToast.show, "Couldn't save your ink, so the pen is off.", resave)
            else unsavedToast.close()
        }
        function onUnreadable() { toast.show("Couldn't read a page's saved ink, so its pen is off.", null) }
    }
    T.Action {
        id: resend
        text: "Retry"
        onTriggered: window.libraryStore.resume()
    }
    Connections {
        target: window.libraryStore
        function onFailed(error: string) { toast.show("Couldn't save the library: " + error, resend) }
        function onRefused() { toast.show("Only images from the vault can go into the library.", null) }
    }
    Connections {
        target: window.workspaceStore
        function onChanged() { history.reconcile(window.exists) }
        function onRefreshFailed() {
            const saved = window.workspaceStore.syncState === WorkspaceStore.SyncState.Offline
            toast.show(saved ? "Couldn't reach the server. Showing the saved copy." : "Couldn't reach the server.",
                       retry)
        }
    }
}

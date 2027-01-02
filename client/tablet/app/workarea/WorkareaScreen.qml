pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design
import Ink.Strokes
import Ink.Query

// Open-page shell: tool rail, page pane, tree and context panels.
Item {
    id: screen
    required property WorkspaceScreen workspace
    required property WorkareaState workarea
    required property QueryClient client
    required property ConflictStore conflictStore
    // The shown page's path and drawn blocks; empty with none.
    required property string path
    required property var blocks
    // The shown page's ink groups that Convert would send.
    required property int convertible
    // The shown page's ink; null with none.
    required property InkStore inkStore
    // Its edits accepted but not sent, as keys.
    required property var held
    // IDs of its edits marked on the page.
    required property var queue
    // The pen is down on the shown page.
    required property bool drawing
    // Pages fill the pane between the rail and docked panels.
    default property alias content: pane.data
    readonly property alias pane: pane
    readonly property bool scrolling: sidebar.scrolling || contextPanel.scrolling
    signal fileOpened(var node)
    signal headingChosen(string heading)
    signal editChosen(string id)
    signal convertRequested()
    signal reviewRequested()
    signal rotateRequested()
    signal exitRequested()

    // Paper side panel, ruled on the edge facing the page.
    component Panel: Rectangle {
        id: panel
        required property int mode
        property bool leftEdge: false
        visible: mode !== WorkareaState.PanelMode.Hidden
        z: mode === WorkareaState.PanelMode.Overlay ? 2 : 0
        enabled: !screen.workarea.scrim || mode === WorkareaState.PanelMode.Overlay
        height: screen.height
        color: Tokens.paper
        MouseArea {
            anchors.fill: parent
            enabled: panel.mode === WorkareaState.PanelMode.Overlay
        }
        Rule {
            z: 1
            vertical: true
            x: panel.leftEdge ? 0 : panel.width - width
            height: panel.height
            color: panel.mode === WorkareaState.PanelMode.Overlay ? Tokens.ink : Tokens.rule
        }
    }

    // A tool's settings, beside the rail button that toggles them.
    component ToolSettings: T.Popup {
        id: settings
        readonly property bool current: (parent as IconButton).checked
        function toggle() { visible = current && !visible }
        onCurrentChanged: close()
        x: parent.width + Tokens.space8
        implicitWidth: contentItem.implicitWidth
        implicitHeight: contentItem.implicitHeight
        contentItem: Column {}
        closePolicy: T.Popup.CloseOnPressOutsideParent
        Connections {
            target: screen
            function onPathChanged() { settings.close() }
        }
        Connections {
            target: menu
            function onAboutToShow() { settings.close() }
        }
    }

    // Keeps its look while a stroke disables the rail.
    component Command: IconButton {
        required property bool possible
        enabled: possible
        icon.color: possible ? Tokens.ink : Tokens.ink3
    }

    // A rail button over its count; with none it is disabled.
    component CountedButton: Column {
        id: counted
        required property int count
        property alias label: button.text
        property alias glyph: button.icon.name
        property alias countColor: number.color
        signal clicked()
        IconButton {
            id: button
            icon.color: counted.count > 0 ? Tokens.ink : Tokens.ink3
            enabled: counted.count > 0
            onClicked: counted.clicked()
        }
        // Its width keeps an empty line, so nothing below moves.
        InkText {
            id: number
            width: Tokens.target
            horizontalAlignment: Text.AlignHCenter
            variant: "meta"
            text: counted.count > 0 ? "[" + String(counted.count).padStart(2, "0") + "]" : ""
        }
    }

    Rectangle {
        id: rail
        readonly property bool writable: screen.inkStore?.writable ?? false
        x: tree.mode === WorkareaState.PanelMode.Docked ? tree.width : 0
        // A palm here during a stroke does nothing.
        enabled: !screen.workarea.scrim && !screen.drawing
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
                text: "Pointer"
                icon.name: "mouse-pointer-2"
                checked: screen.workarea.tool === WorkareaState.Tool.Pointer
                onClicked: screen.workarea.tool = WorkareaState.Tool.Pointer
            }
            IconButton {
                text: "Pen"
                icon.name: "pen-line"
                checked: screen.workarea.tool === WorkareaState.Tool.Pen
                onClicked: {
                    penSettings.toggle()
                    screen.workarea.tool = WorkareaState.Tool.Pen
                }
                ToolSettings {
                    id: penSettings
                    PenMenu {
                        unit: Tokens.scale
                        pen: screen.workarea.pen
                        onPicked: pen => screen.workarea.pen = pen
                    }
                }
            }
            IconButton {
                text: "Select"
                icon.name: "square-dashed"
                checked: screen.workarea.tool === WorkareaState.Tool.Select
                onClicked: screen.workarea.tool = WorkareaState.Tool.Select
            }
            IconButton {
                text: "Eraser"
                icon.name: "eraser"
                checked: screen.workarea.tool === WorkareaState.Tool.Eraser
                onClicked: {
                    eraserSettings.toggle()
                    screen.workarea.tool = WorkareaState.Tool.Eraser
                }
                ToolSettings {
                    id: eraserSettings
                    EraserMenu {
                        unit: Tokens.scale
                        eraser: screen.workarea.eraser
                        onPicked: eraser => screen.workarea.eraser = eraser
                        onEraseAll: {
                            eraserSettings.close()
                            screen.workarea.eraseAllRequested()
                        }
                    }
                }
            }
            Item {
                width: Tokens.target
                height: Tokens.space16
            }
            Command {
                text: "Undo"
                icon.name: "undo-2"
                possible: rail.writable && screen.inkStore.canUndo
                onClicked: screen.inkStore.undo()
            }
            Command {
                text: "Redo"
                icon.name: "redo-2"
                possible: rail.writable && screen.inkStore.canRedo
                onClicked: screen.inkStore.redo()
            }
            Item {
                width: Tokens.target
                height: Tokens.space16
            }
            CountedButton {
                label: "Convert"
                glyph: "scan-text"
                count: screen.convertible
                countColor: Tokens.ink3
                onClicked: screen.convertRequested()
            }
            Item {
                width: Tokens.target
                height: Tokens.space16
            }
            CountedButton {
                label: "Review"
                glyph: "git-compare"
                // Those the Edit Menu can open.
                count: screen.queue.filter(edit => !screen.held[edit]).length
                countColor: Tokens.ink
                onClicked: screen.reviewRequested()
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
        enabled: !screen.workarea.scrim && !menu.visible && !penSettings.visible && !eraserSettings.visible
        x: rail.x + rail.width
        width: (context.mode === WorkareaState.PanelMode.Docked ? context.x : screen.width) - x
        height: screen.height
    }
    Rectangle {
        anchors.fill: parent
        z: 1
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
            id: sidebar
            width: tree.width
            height: tree.height
            store: screen.workspace.store
            vaultName: screen.workspace.vaultName
            selectedPath: screen.workspace.folder.path
            expanded: screen.workspace.expanded
            barHeight: screen.workspace.barHeight
            onFolderOpened: path => screen.workspace.folderOpened(path)
            onFileOpened: node => {
                screen.workarea.closeOverlays()
                screen.fileOpened(node)
            }
            onToggled: path => screen.workspace.toggle(path)
            onRotateRequested: screen.rotateRequested()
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
        ContextPanel {
            id: contextPanel
            width: context.width
            height: context.height
            store: screen.workspace.store
            client: screen.client
            conflictStore: screen.conflictStore
            path: screen.path
            blocks: screen.blocks
            inkStore: screen.inkStore
            held: screen.held
            queue: screen.queue
            drawing: screen.drawing
            onCloseRequested: screen.workarea.toggleContext()
            // A choice made over the page closes the panel.
            onHeadingChosen: heading => {
                screen.workarea.closeOverlays()
                screen.headingChosen(heading)
            }
            onEditChosen: id => {
                screen.workarea.closeOverlays()
                screen.editChosen(id)
            }
            onPageOpened: node => {
                screen.workarea.closeOverlays()
                screen.fileOpened(node)
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Edits one drawing, over the whole of its parent.
Rectangle {
    id: workspace
    required property SceneStore store
    // Of the images in the drawing.
    property alias pictures: editor.pictures
    // An excalidrawLibrary, or null where none is kept.
    property var library: null
    signal closed
    // The host stores this library, then sets it.
    signal libraryEdited(library: excalidrawLibrary)
    // The writer tapped where store.addImage should put one, as faint as nextStyle.
    signal imageWanted(at: point)
    // The writer chose to open what a shape leads to.
    signal linkWanted(link: string)

    readonly property var tools: [
        { value: SceneCanvas.Tool.Select, icon: "mouse-pointer-2", text: "Select" },
        { value: SceneCanvas.Tool.Pen, icon: "pen-line", text: "Pen" },
        { value: SceneCanvas.Tool.Eraser, icon: "eraser", text: "Eraser" },
        { value: SceneCanvas.Tool.Rectangle, icon: "square", text: "Rectangle" },
        { value: SceneCanvas.Tool.Ellipse, icon: "circle", text: "Ellipse" },
        { value: SceneCanvas.Tool.Diamond, icon: "diamond", text: "Diamond" },
        { value: SceneCanvas.Tool.Line, icon: "minus", text: "Line" },
        { value: SceneCanvas.Tool.Arrow, icon: "move-up-right", text: "Arrow" },
        { value: SceneCanvas.Tool.Text, icon: "type", text: "Text" },
        { value: SceneCanvas.Tool.Frame, icon: "frame", text: "Frame" },
        { value: SceneCanvas.Tool.Hand, icon: "hand", text: "Hand" },
        { value: SceneCanvas.Tool.Image, icon: "image", text: "Image" }
    ]
    // Excalidraw's own quick picks, as its files name them.
    readonly property var colors: [
        { value: "#1e1e1e", text: "Black" },
        { value: "#e03131", text: "Red" },
        { value: "#2f9e44", text: "Green" },
        { value: "#1971c2", text: "Blue" },
        { value: "#f08c00", text: "Orange" }
    ]
    readonly property var widths: [{ value: 1, text: "Thin" }, { value: 2, text: "Medium" }, { value: 4, text: "Thick" }]
    // Their samples are 20dp long.
    readonly property var lines: [
        { value: "solid", text: "Solid line", dashes: 1, dash: 20, gap: 0 },
        { value: "dashed", text: "Dashed line", dashes: 3, dash: 5, gap: 2.5 },
        { value: "dotted", text: "Dotted line", dashes: 4, dash: 2, gap: 4 }
    ]
    readonly property var fills: [
        { value: "transparent", text: "No fill" },
        { value: "#ffc9c9", text: "Red fill" },
        { value: "#b2f2bb", text: "Green fill" },
        { value: "#a5d8ff", text: "Blue fill" },
        { value: "#ffec99", text: "Yellow fill" }
    ]
    readonly property var hatches: [
        { value: "solid", text: "Solid fill", lines: 0 },
        { value: "hachure", text: "Hatched fill", lines: 4 },
        { value: "cross-hatch", text: "Cross-hatched fill", lines: 8 }
    ]
    readonly property var sizes: [
        { value: 16, label: "S", text: "Small text" },
        { value: 20, label: "M", text: "Medium text" },
        { value: 28, label: "L", text: "Large text" },
        { value: 36, label: "XL", text: "Extra large text" }
    ]
    // Excalidraw's own three picks, by its numbers; the samples are in the app's fonts.
    readonly property var fonts: [
        { value: 5, icon: "pen-line", sample: "", variant: "documentBody", text: "Hand-drawn text" },
        { value: 6, icon: "", sample: "Aa", variant: "documentBody", text: "Normal text" },
        { value: 8, icon: "", sample: "Aa", variant: "body", text: "Code text" }
    ]
    readonly property var aligns: [
        { value: "left", side: 0, text: "Align left" },
        { value: "center", side: 0.5, text: "Align centre" },
        { value: "right", side: 1, text: "Align right" }
    ]
    // The icons of these are SVG paths on a 24-unit grid.
    readonly property var corners: [
        { value: "sharp", text: "Sharp corners", path: "M5 20 V5 H20" },
        { value: "round", text: "Round corners", path: "M5 20 V15 A10 10 0 0 1 15 5 H20" }
    ]
    readonly property var arrowTypes: [
        { value: "sharp", text: "Sharp arrow", path: "M4 20 V10 L20 6 M14 3 L20 6 L16 12" },
        { value: "round", text: "Curved arrow", path: "M4 20 C4 11 10 7 20 7 M15 2 L20 7 L15 12" },
        { value: "elbow", text: "Elbow arrow", path: "M4 19 H11 V7 H20 M15 2 L20 7 L15 12" }
    ]
    readonly property var sloppiness: [
        { value: 0, text: "Architect", path: "M3 12 H21" },
        { value: 1, text: "Artist", path: "M3 12 C6 8.5 9 8.5 12 12 S18 15.5 21 12" },
        { value: 2, text: "Cartoonist", path: "M3 12 C4.5 4 7.5 4 9 12 S13.5 20 15 12 S19.5 4 21 12" }
    ]
    readonly property var heads: [
        { value: "none", text: "none", path: "M4 12 H20" },
        { value: "arrow", text: "arrow", path: "M3 12 H21 M15 6 L21 12 L15 18" },
        { value: "triangle", text: "triangle", path: "M3 12 H12 M12 6 L21 12 L12 18 Z" },
        { value: "circle", text: "dot", path: "M3 12 H12 A4.5 4.5 0 0 1 21 12 A4.5 4.5 0 0 1 12 12" },
        { value: "bar", text: "bar", path: "M3 12 H20 M20 6 V18" }
    ]
    readonly property var acrossMoves: [
        { text: "Left edges", path: "M4 3 V21 M8 8 H20 M8 16 H14", run: () => store.alignSelection(Qt.Horizontal, 0) },
        { text: "Centres across", path: "M12 3 V21 M5 8 H19 M8 16 H16", run: () => store.alignSelection(Qt.Horizontal, 0.5) },
        { text: "Right edges", path: "M20 3 V21 M4 8 H16 M10 16 H16", run: () => store.alignSelection(Qt.Horizontal, 1) },
        { text: "Even gaps across", path: "M4 4 V20 M20 4 V20 M10 8 H14 V16 H10 Z", least: 3, run: () => store.distributeSelection(Qt.Horizontal) }
    ]
    readonly property var downMoves: [
        { text: "Top edges", path: "M3 4 H21 M8 8 V20 M16 8 V14", run: () => store.alignSelection(Qt.Vertical, 0) },
        { text: "Centres down", path: "M3 12 H21 M8 5 V19 M16 8 V16", run: () => store.alignSelection(Qt.Vertical, 0.5) },
        { text: "Bottom edges", path: "M3 20 H21 M8 4 V16 M16 10 V16", run: () => store.alignSelection(Qt.Vertical, 1) },
        { text: "Even gaps down", path: "M4 4 H20 M4 20 H20 M8 10 H16 V14 H8 Z", least: 3, run: () => store.distributeSelection(Qt.Vertical) }
    ]
    readonly property var flips: [
        { text: "Flip across", path: "M12 3 V21 M8 7 V17 H3 Z M16 7 V17 H21 Z", run: () => store.flipSelection(Qt.Horizontal) },
        { text: "Flip down", path: "M3 12 H21 M7 8 H17 V3 Z M7 16 H17 V21 Z", run: () => store.flipSelection(Qt.Vertical) }
    ]
    // Of the next element, under Excalidraw's names.
    property var nextStyle: ({
        strokeColor: "#1e1e1e",
        strokeWidth: 1,
        strokeStyle: "solid",
        backgroundColor: "transparent",
        fillStyle: "solid",
        fontSize: 20,
        opacity: 100,
        fontFamily: 5,
        textAlign: "left",
        edges: "round",
        roughness: 0,
        arrowType: "round",
        startArrowhead: "none",
        endArrowhead: "arrow"
    })
    // The palette that takes the next picked colour, or null.
    property MoreColors pickingFor: null
    // What was copied last, as a scene.
    property var clipboard: null
    // What the style buttons show; a mixed selection checks none.
    readonly property var shownStyle: store.hasSelection ? store.selectionStyle : nextStyle
    readonly property real barHeight: Tokens.headerHeight + Tokens.target + Tokens.space8

    // Whether the selection has this key of the style, or else what the tool draws.
    function hasStyle(key: string): bool {
        return store.hasSelection ? shownStyle[key] !== undefined : editor.styleKeys.includes(key)
    }

    // Styles the selection, and whatever comes next.
    function choose(key: string, value: var) {
        pickingFor = null
        nextStyle = Object.assign({}, nextStyle, { [key]: value })
        if (store.hasSelection) store.setStyle({ [key]: value })
    }

    function paste(scene: excalidrawScene) {
        // Another tool shows no selection.
        editor.tool = SceneCanvas.Tool.Select
        store.pasteScene(scene, editor.view.toScene(Qt.point(editor.width / 2, editor.height / 2)))
    }

    // The chosen point of a line goes alone.
    function erase() {
        if (store.hasPoint) store.removePoint()
        else store.deleteSelection()
    }

    // An edit under a held selection would misplace it.
    readonly property bool canEdit: store.writable && !editor.isSelecting

    anchors.fill: parent
    color: Tokens.paper
    onPickingForChanged: {
        if (pickingFor) hint.show("Tap a colour in the drawing", stopPicking)
        else hint.close()
    }

    component Command: IconButton {
        icon.color: enabled ? Tokens.ink : Tokens.ink3
    }

    // One value for one key of the style.
    component Choice: IconButton {
        required property var modelData
        required property string key
        text: modelData.text
        checked: workspace.shownStyle[key] === modelData.value
        onClicked: workspace.choose(key, modelData.value)
    }

    // Offers any colour for one key of the style.
    component Colors: MoreColors {
        id: colors
        required property string key
        current: workspace.shownStyle[key] ?? ""
        color: workspace.store.colorOf(current)
        onChosen: color => workspace.choose(key, color)
        onPickWanted: workspace.pickingFor = colors
    }

    // A titled row of choices, for shapes that have the key.
    component Choices: Column {
        id: choices
        required property string key
        required property string title
        required property var options
        // What sets its buttons' names apart from those of another row.
        property string prefix
        property bool isMirrored
        readonly property bool applies: workspace.hasStyle(key)
        visible: applies
        spacing: Tokens.space4
        Title { text: choices.title }
        Row {
            Repeater {
                model: choices.options
                Choice {
                    id: option
                    key: choices.key
                    text: choices.prefix + modelData.text
                    contentItem: VectorPath {
                        path: option.modelData.path
                        mirror: choices.isMirrored
                    }
                }
            }
        }
    }

    component Moves: Row {
        id: moves
        required property var options
        Repeater {
            model: moves.options
            Command {
                id: move
                required property var modelData
                text: modelData.text
                enabled: workspace.canEdit && workspace.store.alignable >= (modelData.least ?? 0)
                contentItem: VectorPath {
                    path: move.modelData.path
                    color: move.icon.color
                }
                onClicked: modelData.run()
            }
        }
    }

    component OpacityStep: T.Action {
        required property int value
        text: value + "%"
        onTriggered: workspace.choose("opacity", value)
    }

    component Arrangement: T.Action {
        enabled: workspace.store.hasSelection
    }

    component Reorder: Arrangement {
        required property int to
        onTriggered: workspace.store.orderSelection(to)
    }

    // Keeps touches from what lies under the workspace.
    MouseArea {
        anchors.fill: parent
    }
    Row {
        x: Tokens.space8
        y: Tokens.space8
        spacing: Tokens.space8
        Button {
            text: "Done"
            onClicked: workspace.closed()
        }
        Command {
            text: "Undo"
            icon.name: "undo-2"
            enabled: workspace.canEdit && workspace.store.canUndo
            onClicked: workspace.store.undo()
        }
        Command {
            text: "Redo"
            icon.name: "redo-2"
            enabled: workspace.canEdit && workspace.store.canRedo
            onClicked: workspace.store.redo()
        }
        Command {
            text: "Delete"
            icon.name: "trash-2"
            enabled: workspace.canEdit && workspace.store.hasSelection
            onClicked: workspace.erase()
        }
        Command {
            id: arrange
            text: "Arrange"
            icon.name: "more-horizontal"
            enabled: workspace.canEdit
                     && (workspace.store.hasSelection || workspace.store.hasLocked || workspace.clipboard !== null)
            onClicked: arrangements.open()
            Menu {
                id: arrangements
                y: arrange.height
                // Keeps the pen off the drawing behind it.
                modal: true
                // It lists only what can be done.
                onAboutToShow: actions = choices.filter(each => each.enabled)
                readonly property list<T.Action> choices: [
                    Arrangement {
                        text: "Cut"
                        onTriggered: {
                            workspace.clipboard = workspace.store.copySelection()
                            workspace.erase()
                        }
                    },
                    Arrangement {
                        text: "Copy"
                        onTriggered: workspace.clipboard = workspace.store.copySelection()
                    },
                    T.Action {
                        text: "Paste"
                        enabled: workspace.clipboard !== null
                        onTriggered: workspace.paste(workspace.clipboard)
                    },
                    Arrangement {
                        text: "Duplicate"
                        onTriggered: workspace.store.duplicateSelection()
                    },
                    T.Action {
                        // In pixels; the pictures here may be smaller copies.
                        readonly property size original: workspace.store.canCrop
                                                         ? workspace.store.originalSize(workspace.pictures) : Qt.size(0, 0)
                        text: "Crop"
                        enabled: original.width > 0
                        onTriggered: workspace.store.startCrop(original)
                    },
                    T.Action {
                        text: "Add to library"
                        enabled: workspace.library !== null && workspace.store.canCollect
                        onTriggered: workspace.libraryEdited(workspace.store.collectSelection(workspace.library))
                    },
                    T.Action {
                        text: "Group"
                        enabled: workspace.store.canGroup
                        onTriggered: workspace.store.groupSelection()
                    },
                    T.Action {
                        text: "Ungroup"
                        enabled: workspace.store.canUngroup
                        onTriggered: workspace.store.ungroupSelection()
                    },
                    Reorder {
                        text: "Bring to front"
                        to: Excalidraw.ToFront
                    },
                    Reorder {
                        text: "Bring forward"
                        to: Excalidraw.Forward
                    },
                    Reorder {
                        text: "Send backward"
                        to: Excalidraw.Backward
                    },
                    Reorder {
                        text: "Send to back"
                        to: Excalidraw.ToBack
                    },
                    T.Action {
                        text: "Link"
                        enabled: workspace.store.canLink
                        onTriggered: {
                            linking.text = workspace.store.selectionLink
                            linking.open()
                        }
                    },
                    T.Action {
                        text: "Remove link"
                        enabled: workspace.store.selectionLink !== ""
                        onTriggered: workspace.store.setLink("")
                    },
                    Arrangement {
                        text: "Lock"
                        onTriggered: workspace.store.lockSelection()
                    },
                    T.Action {
                        text: "Unlock all"
                        enabled: workspace.store.hasLocked
                        onTriggered: workspace.store.unlockAll()
                    }
                ]
            }
        }
        Command {
            id: outline
            text: "Shape"
            enabled: workspace.canEdit && (workspace.store.hasSelection || corners.applies || sloppiness.applies)
            contentItem: VectorPath {
                path: "M4 8 H20 M4 16 H20 M9 5 V11 M15 13 V19"
                color: outline.icon.color
            }
            onClicked: shaping.open()
            Panel {
                id: shaping
                y: outline.height
                contentItem: Row {
                    Column {
                        spacing: Tokens.space8
                        Choices {
                            id: corners
                            key: "edges"
                            title: "Corners"
                            options: workspace.corners
                        }
                        Choices {
                            key: "arrowType"
                            title: "Bends of the arrow"
                            options: workspace.arrowTypes
                        }
                        Choices {
                            key: "startArrowhead"
                            title: "Start of the arrow"
                            options: workspace.heads
                            prefix: "Start "
                            isMirrored: true
                        }
                        Choices {
                            key: "endArrowhead"
                            title: "End of the arrow"
                            options: workspace.heads
                            prefix: "End "
                        }
                        Choices {
                            id: sloppiness
                            key: "roughness"
                            title: "Sloppiness"
                            options: workspace.sloppiness
                        }
                        Column {
                            visible: workspace.store.alignable > 1
                            spacing: Tokens.space4
                            Title { text: "Align" }
                            Moves { options: workspace.acrossMoves }
                            Moves { options: workspace.downMoves }
                        }
                        Column {
                            visible: workspace.store.hasSelection
                            spacing: Tokens.space4
                            Title { text: "Flip" }
                            Moves { options: workspace.flips }
                        }
                    }
                    IconButton {
                        text: "Close"
                        icon.name: "x"
                        onClicked: shaping.close()
                    }
                }
            }
        }
        Row {
            leftPadding: Tokens.space8
            spacing: Tokens.space16
            enabled: workspace.store.writable
            // Only texts have these.
            visible: workspace.hasStyle("fontSize")
            Row {
                Repeater {
                    model: workspace.sizes
                    Choice {
                        id: size
                        key: "fontSize"
                        contentItem: InkText {
                            variant: "bodyStrong"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideNone
                            text: size.modelData.label
                        }
                    }
                }
            }
            Row {
                Repeater {
                    model: workspace.fonts
                    Choice {
                        id: family
                        key: "fontFamily"
                        contentItem: Item {
                            Icon {
                                name: family.modelData.icon
                                color: Tokens.ink
                            }
                            InkText {
                                anchors.centerIn: parent
                                variant: family.modelData.variant
                                text: family.modelData.sample
                            }
                        }
                    }
                }
            }
            Row {
                visible: workspace.hasStyle("textAlign")
                Repeater {
                    model: workspace.aligns
                    Choice {
                        id: align
                        key: "textAlign"
                        contentItem: Item {
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                spacing: Tokens.dp(3)
                                Repeater {
                                    model: [1, 0.6, 1, 0.6]
                                    Rectangle {
                                        required property real modelData
                                        x: (parent.width - width) * align.modelData.side
                                        width: parent.width * modelData
                                        height: Tokens.dp(2)
                                        color: Tokens.ink
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Row {
        anchors.right: workspace.right
        anchors.rightMargin: Tokens.space8
        y: Tokens.space8
        IconButton {
            text: "Zoom out"
            icon.name: "minus"
            onClicked: editor.view.zoomBy(0.8)
        }
        IconButton {
            text: "Zoom in"
            icon.name: "plus"
            onClicked: editor.view.zoomBy(1.25)
        }
        IconButton {
            text: "Fit"
            icon.name: "scan"
            onClicked: editor.fit()
        }
    }
    Row {
        x: Tokens.space8
        y: Tokens.headerHeight
        // The buttons take almost all of an upright screen.
        spacing: {
            const buttons = Array.from(children).reduce((width, each) => width + each.width, 0)
            return Math.min(Tokens.space16, Math.floor((workspace.width - x - buttons) / (children.length - 1)))
        }
        enabled: workspace.store.writable
        Row {
            Repeater {
                model: workspace.colors
                Choice {
                    id: swatch
                    key: "strokeColor"
                    contentItem: Rectangle {
                        color: swatch.modelData.value
                    }
                }
            }
            Colors {
                key: "strokeColor"
                text: "More colours"
                picks: workspace.colors
            }
        }
        Row {
            Repeater {
                model: workspace.widths
                Choice {
                    id: step
                    key: "strokeWidth"
                    contentItem: Item {
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: Tokens.stroke * step.modelData.value
                            color: Tokens.ink
                        }
                    }
                }
            }
        }
        Row {
            Repeater {
                model: workspace.lines
                Choice {
                    id: line
                    key: "strokeStyle"
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: Tokens.dp(line.modelData.gap)
                            Repeater {
                                model: line.modelData.dashes
                                Rectangle {
                                    width: Tokens.dp(line.modelData.dash)
                                    height: Tokens.dp(2)
                                    color: Tokens.ink
                                }
                            }
                        }
                    }
                }
            }
        }
        Row {
            Repeater {
                model: workspace.fills
                Choice {
                    id: fill
                    key: "backgroundColor"
                    contentItem: Swatch { color: fill.modelData.value }
                }
            }
            Colors {
                key: "backgroundColor"
                text: "More fills"
                picks: workspace.fills
            }
        }
        Row {
            Repeater {
                model: workspace.hatches
                Choice {
                    id: hatch
                    key: "fillStyle"
                    contentItem: Rectangle {
                        clip: true
                        color: hatch.modelData.lines ? Tokens.paper : Tokens.rule
                        border.width: Tokens.hairline
                        border.color: Tokens.ink
                        Repeater {
                            model: hatch.modelData.lines
                            Rectangle {
                                required property int index
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: (index % 4 - 1.5) * Tokens.dp(7)
                                width: parent.width * 1.5
                                height: Tokens.hairline
                                rotation: index < 4 ? -45 : 45
                                color: Tokens.ink
                            }
                        }
                    }
                }
            }
        }
        IconButton {
            id: fade
            text: "Opacity"
            padding: 0
            contentItem: InkText {
                variant: "small"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideNone
                // A mixed selection shows no number.
                text: (workspace.shownStyle.opacity ?? "") + "%"
            }
            onClicked: opacities.open()
            Menu {
                id: opacities
                x: fade.width - width
                y: fade.height
                // Keeps the pen off the drawing behind it.
                modal: true
                OpacityStep { value: 20 }
                OpacityStep { value: 40 }
                OpacityStep { value: 60 }
                OpacityStep { value: 80 }
                OpacityStep { value: 100 }
            }
        }
    }
    Column {
        x: Tokens.space8
        y: workspace.barHeight + Tokens.space12
        spacing: Tokens.space8
        Repeater {
            model: workspace.tools
            IconButton {
                required property var modelData
                text: modelData.text
                icon.name: modelData.icon
                checked: editor.tool === modelData.value
                onClicked: {
                    workspace.pickingFor = null
                    editor.tool = modelData.value
                }
            }
        }
        Command {
            id: shelf
            text: "Library"
            visible: workspace.library !== null
            enabled: workspace.canEdit
            contentItem: VectorPath {
                path: "M4 4 V20 H9 V4 Z M9 4 V20 H14 V4 M15.5 5 L19.5 4 L22 19 L18 20 Z"
                color: shelf.icon.color
            }
            onClicked: items.open()
            LibraryPanel {
                id: items
                x: shelf.width + Tokens.space8
                y: shelf.height - height
                library: workspace.library
                onPicked: item => workspace.paste(item)
                onEdited: library => workspace.libraryEdited(library)
            }
        }
    }
    TextEntry {
        id: linking
        // Keeps the pen and fingers off everything behind it.
        modal: true
        placeholder: "Link"
        onAccepted: text => workspace.store.setLink(text)
    }
    CanvasMenu {
        id: canvasMenu
        x: Tokens.space8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Tokens.space12
        enabled: workspace.canEdit
        store: workspace.store
        onPickWanted: palette => workspace.pickingFor = palette
    }
    SceneEditor {
        id: editor
        x: Tokens.railWidth
        y: workspace.barHeight
        width: workspace.width - x
        height: workspace.height - y
        store: workspace.store
        style: workspace.nextStyle
        snapsToObjects: canvasMenu.snapsToObjects
        picksColor: workspace.pickingFor !== null
        onColorPicked: color => {
            const palette = workspace.pickingFor
            workspace.pickingFor = null
            // A finger may have cancelled while the pen was down.
            palette?.chosen(color)
        }
        onImageWanted: at => workspace.imageWanted(at)
        onLinkWanted: link => workspace.linkWanted(link)
        function fit() {
            view.center(Tokens.scale)
        }
        onWidthChanged: fit()
        onHeightChanged: fit()
        Component.onCompleted: fit()
    }
    Rule {
        y: workspace.barHeight - height
        width: workspace.width
    }
    Rule {
        vertical: true
        x: Tokens.railWidth - width
        y: workspace.barHeight
        height: editor.height
    }
    T.Action {
        id: stopPicking
        text: "Cancel"
        onTriggered: workspace.pickingFor = null
    }
    Toast {
        id: hint
        // Stays until the pen picks a colour.
        duration: 0x7fffffff
        parent: editor
    }
    T.Action {
        id: resave
        text: "Retry"
        onTriggered: workspace.store.resave()
    }
    Toast {
        id: unsaved
        // Stays until the drawing is saved.
        duration: 0x7fffffff
        parent: editor
    }
    Connections {
        target: workspace.store
        function onSaveSettled() {
            // Retry closes the toast after it has run.
            if (workspace.store.writable) unsaved.close()
            else Qt.callLater(unsaved.show, "Couldn't save your drawing, so the pen is off.", resave)
        }
    }
}

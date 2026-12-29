import QtQuick
import QtQuick.Templates as T
import Ink.Design

// A drawing that the pen changes with one tool.
Item {
    id: editor
    required property SceneStore store
    property alias tool: canvas.tool
    property alias style: canvas.style
    readonly property alias styleKeys: canvas.styleKeys
    property alias snapsToObjects: canvas.snapsToObjects
    property alias picksColor: canvas.picksColor
    readonly property alias view: shown
    property alias pictures: shown.pictures
    // Whether the pen is down with the selection or a lasso.
    readonly property bool isSelecting: input.drawingActive && tool === SceneCanvas.Tool.Select
    // A tap with the image tool, in scene coordinates.
    signal imageWanted(at: point)
    // The pen took a colour from the drawing.
    signal colorPicked(color: string)
    // The writer chose to open what a shape leads to.
    signal linkWanted(link: string)
    // What the text panel changes while it is open.
    property excalidrawTextTarget target
    // The drawing with what was typed so far, while the text panel is open.
    // Reading the scene follows it, as it may change meanwhile.
    readonly property var draft: panel.visible && store.scene ? store.draft(target, panel.text, style) : null
    // Moves the drawing up, so that the text shows above the panel.
    readonly property real lift: {
        if (!draft) return 0
        const room = height - panel.height
        const middle = (draft.box.y + draft.box.height / 2 - shown.offset.y) * shown.zoom
        const bottom = middle + draft.box.height / 2 * shown.zoom + Tokens.space8
        // A label lies in the middle of a tall shape; writing goes on at a text's end.
        const needed = target.containerId ? Math.min(bottom - room, middle - room / 2) : bottom - room
        return Math.max(0, Math.ceil(needed))
    }

    clip: true
    onToolChanged: {
        input.cancelCapture()
        store.clearSelection()
        // Only the select tool marks what is locked.
        canvas.update()
    }
    Component.onCompleted: store.clearSelection()
    // What the pen holds belongs to the store before.
    onStoreChanged: if (isSelecting) input.cancelCapture()

    SceneView {
        id: shown
        anchors.fill: parent
        anchors.topMargin: -editor.lift
        scene: editor.draft?.scene ?? canvas.scene
        gridColor: Tokens.rule
        onViewportChanged: canvas.update()
        Rectangle {
            readonly property rect box: editor.draft?.box ?? Qt.rect(0, 0, 0, 0)
            visible: panel.visible
            x: (box.x - shown.offset.x) * shown.zoom - Tokens.space4
            y: (box.y - shown.offset.y) * shown.zoom - Tokens.space4
            width: box.width * shown.zoom + Tokens.space8
            height: box.height * shown.zoom + Tokens.space8
            color: "transparent"
            border.width: Tokens.hairline
            border.color: Tokens.ink
        }
    }
    SceneCanvas {
        id: canvas
        anchors.fill: shown
        // The selection's frame does not follow what is typed.
        visible: !panel.visible
        store: editor.store
        view: shown
        unit: Tokens.scale
        trailColor: Tokens.rule
        guideColor: Tokens.ink
        handleColor: Tokens.paper
        onTextChosen: target => {
            editor.target = target
            panel.text = target.text
            panel.open()
        }
        onImageWanted: at => {
            // As in Excalidraw, whether or not an image follows.
            editor.tool = SceneCanvas.Tool.Select
            editor.imageWanted(at)
        }
        onColorPicked: color => editor.colorPicked(color)
        onLockedChosen: (id, at) => {
            unlocking.element = id
            unlocking.x = at.x
            unlocking.y = at.y
            unlocking.open()
        }
        onLinkChosen: (link, at) => {
            leading.link = link
            leading.x = at.x
            leading.y = at.y
            leading.open()
        }
    }
    Panel {
        id: leading
        property string link
        contentItem: T.AbstractButton {
            text: leading.link
            implicitWidth: Math.min(address.implicitWidth, Tokens.dp(320)) + 2 * padding
            implicitHeight: Math.max(Tokens.target, address.implicitHeight + 2 * padding)
            padding: Tokens.space8
            contentItem: InkText {
                id: address
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WrapAnywhere
                text: leading.link
            }
            onClicked: {
                leading.close()
                editor.linkWanted(leading.link)
            }
        }
    }
    Menu {
        id: unlocking
        property string element
        // Keeps the pen off the drawing behind it.
        modal: true
        margins: Tokens.space8
        T.Action {
            text: "Unlock"
            onTriggered: editor.store.unlock(unlocking.element)
        }
    }
    SceneStrokeSurface {
        id: input
        anchors.fill: parent
        // Leaves the pen to the drag below.
        enabled: editor.store.writable && (editor.tool !== SceneCanvas.Tool.Hand || editor.picksColor)
        captureOnly: true
        fingerEnabled: Qt.platform.os === "osx"
        onSampleCaptured: (position, pressure) => canvas.addSample(position, pressure)
        onStrokeCaptured: canvas.finish()
        onDrawingActiveChanged: canvas.cancel()
    }
    DragHandler {
        // The scene point that stays under the finger.
        property point held
        target: null
        enabled: !input.drawingActive
        onActiveChanged: {
            held = shown.toScene(centroid.pressPosition)
            follow()
        }
        onCentroidChanged: follow()
        function follow() {
            const at = centroid.position
            if (active) shown.offset = Qt.point(held.x - at.x / shown.zoom, held.y - at.y / shown.zoom)
        }
    }
    ScenePinchGesture {
        anchors.fill: parent
        onStarted: shown.startPinch()
        onUpdated: (scale, centre, translation) => shown.pinch(scale, centre, translation)
        onCanceled: shown.cancelPinch()
    }
    TextEntry {
        id: panel
        // Keeps the pen and fingers off everything behind it.
        modal: true
        placeholder: "Text"
        onAccepted: text => editor.store.write(editor.target, text, editor.style)
    }
}

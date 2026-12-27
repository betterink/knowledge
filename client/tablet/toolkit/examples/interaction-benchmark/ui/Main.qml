import QtQuick 2.15
import QtQuick.Window 2.15
import Ink.Design
import Ink.Toolkit 1.0
import "qrc:/toolkit"

Window {
    id: window
    width: benchmarkFullscreen ? Screen.width : 900
    height: benchmarkFullscreen ? Screen.height : 1200
    visible: true
    visibility: benchmarkFullscreen ? Window.FullScreen : Window.Windowed
    color: "white"
    title: "Ink · standalone interaction benchmark"
    property int page: 0
    onPageChanged: {
        displayControl.setCanvasActive(page === 2)
        displayControl.requestCleanup()
        entry.visible = page === 3
    }
    property real u: Math.max(0.65, surface.width / 900)
    Binding {
        target: Tokens
        property: "scale"
        value: Math.max(0.65, Math.min(surface.width, surface.height) / 900)
    }
    RotatedSurface {
    id: surface
    Column {
        id: header
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        anchors.margins: 16 * window.u
        spacing: 12 * window.u
        Text { text: "INK · STANDALONE · NO APPLOAD / KOTLIN"; font.pixelSize: 20 * window.u }
        Row {
            width: parent.width; spacing: 8 * window.u
            Repeater {
                model: ["Scroll", "Drag", "Pen", "Type", "Rotate", "Exit"]
                Button {
                    required property string modelData
                    required property int index
                    width: (header.width - 40 * window.u) / 6
                    height: 54 * window.u
                    label: modelData
                    onClicked: {
                        if (index === 5) Qt.quit()
                        else if (index === 4) surface.rotate()
                        else window.page = index
                    }
                }
            }
        }
        Row {
            width: parent.width; spacing: 8 * window.u
            Button {
                width: (header.width - 8 * window.u) * 0.68
                height: 48 * window.u
                label: displayControl.status
                onClicked: if (displayControl.available) displayControl.enabled = !displayControl.enabled
            }
            Button {
                width: (header.width - 8 * window.u) * 0.32
                height: 48 * window.u
                label: "Clean display"
                onClicked: displayControl.cleanNow()
            }
        }
    }
    Item {
        id: body
        anchors.top: header.bottom; anchors.bottom: parent.bottom
        anchors.left: parent.left; anchors.right: parent.right
        anchors.margins: 16 * window.u
        DocumentList {
            anchors.fill: parent; visible: window.page === 0
            scaleFactor: window.u; controller: displayControl
        }
        DragSurface {
            anchors.fill: parent; visible: window.page === 1
            scaleFactor: window.u; controller: displayControl
        }
        Item {
            anchors.fill: parent; visible: window.page === 2
            Column {
                id: penControls
                width: parent.width; spacing: 8 * window.u
                Text {
                    width: parent.width; wrapMode: Text.WordWrap; font.pixelSize: 18 * window.u
                    text: "Pen benchmark: compare sustained Pen mode against default. Pause after writing for software paint timing; this is not physical display latency."
                }
                Row {
                    width: parent.width; spacing: 8 * window.u
                    Button { width: (penControls.width - 8 * window.u) / 2; label: "Clear strokes"; onClicked: ink.clear() }
                    Button {
                        width: (penControls.width - 8 * window.u) / 2
                        label: ink.fingerEnabled ? "Finger / mouse: ON" : "Finger / mouse: OFF"
                        onClicked: ink.fingerEnabled = !ink.fingerEnabled
                    }
                }
                Button {
                    width: penControls.width
                    label: displayControl.canvasPenMode ? "Canvas: sustained Pen mode (tap to compare)" : "Canvas: default mode (tap to compare)"
                    onClicked: if (!ink.drawingActive) displayControl.canvasPenMode = !displayControl.canvasPenMode
                }
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: ink.timingSummary
                    font.pixelSize: 16 * window.u
                }
                Text {
                    text: "Tablet events: " + ink.tabletEvents + " · strokes: " + ink.strokeCount
                    font.pixelSize: 18 * window.u
                }
            }
            Rectangle {
                anchors.top: penControls.bottom; anchors.topMargin: 12 * window.u
                anchors.bottom: parent.bottom; width: parent.width
                color: "white"; border.color: "black"; clip: true
                StrokeSurface {
                    id: ink; objectName: "strokeSurface"; anchors.fill: parent; anchors.margins: 2
                    onDrawingActiveChanged: displayControl.setInkActive(drawingActive)
                    onVisibleChanged: if (!visible) displayControl.setInkActive(false)
                }
            }
        }
        Column {
            width: parent.width; visible: window.page === 3; spacing: 8 * window.u
            Button {
                width: parent.width; label: "Edit"
                onClicked: {
                    entry.text = note.text
                    entry.open()
                }
            }
            InkText { id: note; width: parent.width; wrapMode: Text.Wrap }
        }
    }
    TextEntry {
        id: entry
        placeholder: "Type with these keys or a keyboard"
        onAccepted: text => note.text = text
    }
    }
}

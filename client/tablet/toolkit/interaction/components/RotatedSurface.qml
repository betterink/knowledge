import QtQuick 2.15
import QtQuick.Templates 2.15 as T

// Lays its children out in quarter turns of its parent.
Item {
    id: surface
    property int quarterTurns: 0
    readonly property bool landscape: width > height
    function rotate() { quarterTurns = (quarterTurns + 1) % 4 }
    anchors.centerIn: parent
    width: quarterTurns % 2 ? parent.height : parent.width
    height: quarterTurns % 2 ? parent.width : parent.height
    rotation: quarterTurns * 90
    // Popups render in the window overlay; hold it in this frame.
    readonly property Item overlay: T.Overlay.overlay
    function alignOverlay() {
        if (!overlay) return
        overlay.x = x
        overlay.y = y
        overlay.width = width
        overlay.height = height
        overlay.rotation = rotation
    }
    onOverlayChanged: alignOverlay()
    onXChanged: alignOverlay()
    onYChanged: alignOverlay()
    onWidthChanged: alignOverlay()
    onHeightChanged: alignOverlay()
    onRotationChanged: alignOverlay()
    Connections {
        target: surface.overlay
        function onXChanged() { surface.alignOverlay() }
        function onYChanged() { surface.alignOverlay() }
        function onWidthChanged() { surface.alignOverlay() }
        function onHeightChanged() { surface.alignOverlay() }
        function onRotationChanged() { surface.alignOverlay() }
    }
}

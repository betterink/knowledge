import QtQuick

// The panel around a tool's choices, and the parts that both menus and the toolbar share.
Rectangle {
    id: menu
    required property real unit
    default property alias choices: column.data
    readonly property real cell: 60 * unit
    readonly property real inset: 18 * unit

    // Takes a pen as well as a finger, and keeps the press from what lies below.
    component Tap: TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
    }
    component Cell: Rectangle {
        id: tile
        required property ToolMenu panel
        property bool chosen: false
        property alias outline: glyph.outline
        property alias solid: glyph.solid
        property alias weight: glyph.weight
        readonly property color ink: chosen ? "white" : "black"
        signal tapped()
        width: panel.cell
        height: width
        color: chosen ? "black" : "white"
        Tap { onTapped: tile.tapped() }
        ToolIcon {
            id: glyph
            visible: outline !== ""
            anchors.centerIn: parent
            width: 28 * tile.panel.unit
            height: width
            color: tile.ink
        }
    }
    component Dot: Rectangle {
        required property real unit
        property color outline: "black"
        height: width
        radius: width / 2
        border { color: outline; width: Math.max(1, 1.5 * unit) }
    }
    component Title: Text {
        required property real unit
        height: 44 * unit
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: 15 * unit
    }
    component Rule: Rectangle {
        required property ToolMenu panel
        x: -panel.inset
        width: panel.width
        height: 1
        color: "black"
    }

    width: 3 * cell + 2 * inset
    height: column.height + inset / 2
    border.color: "black"
    // Taps between the choices stay in the menu.
    Tap {}
    Column {
        id: column
        x: menu.inset
    }
}

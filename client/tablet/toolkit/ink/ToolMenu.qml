import QtQuick
import Ink.Design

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
        longPressThreshold: 0
    }
    component Cell: Rectangle {
        id: tile
        required property ToolMenu panel
        property bool chosen: false
        property alias outline: glyph.outline
        property alias solid: glyph.solid
        property alias weight: glyph.weight
        signal tapped()
        width: panel.cell
        height: width
        color: chosen || touch.pressed ? Tokens.wash : Tokens.paper
        Tap {
            id: touch
            onTapped: tile.tapped()
        }
        ToolIcon {
            id: glyph
            visible: outline !== ""
            anchors.centerIn: parent
            width: 28 * tile.panel.unit
            height: width
            color: Tokens.ink
        }
    }
    // Only white needs an outline.
    component Dot: Rectangle {
        id: dot
        required property real unit
        height: width
        radius: width / 2
        border { color: Qt.colorEqual(dot.color, Tokens.paper) ? Tokens.ink : dot.color; width: Math.max(1, 1.5 * unit) }
    }
    component Title: Text {
        required property real unit
        height: 44 * unit
        verticalAlignment: Text.AlignVCenter
        color: Tokens.ink
        font.pixelSize: 15 * unit
    }
    component Rule: Rectangle {
        required property ToolMenu panel
        x: -panel.inset
        width: panel.width
        height: Tokens.hairline
        color: Tokens.rule
    }
    // A panel's border, drawn over its choices.
    component Frame: Rectangle {
        anchors.fill: parent
        color: "transparent"
        border { color: Tokens.ink; width: Tokens.hairline }
    }

    width: 3 * cell + 2 * inset
    height: column.height + inset / 2
    color: Tokens.paper
    // Taps between the choices stay in the menu.
    Tap {}
    Column {
        id: column
        x: menu.inset
    }
    Frame {}
}

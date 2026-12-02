import QtQuick

// Registration cross over a panel join; place it at (joinX - arm, joinY - arm).
Item {
    id: tick
    readonly property real arm: Math.round(Tokens.dp(6))
    implicitWidth: 2 * arm + Tokens.hairline
    implicitHeight: implicitWidth
    Rectangle {
        y: tick.arm
        width: tick.width
        height: Tokens.hairline
        color: Tokens.ink
    }
    Rectangle {
        x: tick.arm
        width: Tokens.hairline
        height: tick.height
        color: Tokens.ink
    }
}

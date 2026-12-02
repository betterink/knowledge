import QtQuick

// The accent square that marks where you are; hollow ink when stale.
Rectangle {
    property bool hollow: false
    implicitWidth: Math.round(Tokens.dp(8))
    implicitHeight: implicitWidth
    color: hollow ? "transparent" : Tokens.accent
    border.width: hollow ? Tokens.hairline : 0
    border.color: Tokens.ink
}

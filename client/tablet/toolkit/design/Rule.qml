import QtQuick

// Hairline divider; vertical for a column rule.
Rectangle {
    property bool vertical: false
    implicitWidth: vertical ? Tokens.hairline : 0
    implicitHeight: vertical ? 0 : Tokens.hairline
    color: Tokens.rule
}

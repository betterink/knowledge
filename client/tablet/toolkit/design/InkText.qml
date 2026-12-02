import QtQuick

// Plain text set in one Tokens.type role.
Text {
    property string variant: "body"
    color: Tokens.ink
    font: Tokens.font(variant)
    elide: Text.ElideRight
    textFormat: Text.PlainText
}

import QtQuick

// Plain text set in one Tokens.type role.
Text {
    property string variant: "body"
    property bool struck
    property bool underlined
    color: Tokens.ink
    font: {
        const role = Tokens.font(variant)
        role.strikeout = struck
        role.underline = underlined
        return role
    }
    elide: Text.ElideRight
    textFormat: Text.PlainText
}

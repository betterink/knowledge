import QtQuick

// Static cue over a view's bottom edge: a hairline and "+N" items below.
Rectangle {
    id: cue
    required property Flickable flickable
    property int count
    property int columns: 1
    property real rowHeight
    // Where "+N" starts.
    property real inset
    // Items in rows that end below the cue's top edge.
    readonly property int hidden: {
        if (cue.flickable.atYEnd) return 0
        const rows = Math.ceil(cue.count / cue.columns)
        const top = cue.flickable.contentY + cue.flickable.height - cue.height
        const below = Math.min(rows, Math.max(0, Math.ceil(Math.round(rows * cue.rowHeight - top) / cue.rowHeight)))
        return Math.max(0, cue.count - cue.columns * (rows - below))
    }
    implicitHeight: Tokens.space32
    visible: hidden > 0
    color: Tokens.paper
    // Lets the last row scroll clear of the cue.
    Binding {
        target: cue.flickable
        property: "bottomMargin"
        value: cue.flickable.contentHeight > cue.flickable.height ? cue.height : 0
    }
    Rule {
        width: cue.width
    }
    InkText {
        x: cue.inset
        anchors.verticalCenter: cue.verticalCenter
        variant: "meta"
        color: Tokens.ink3
        text: "+" + cue.hidden
    }
}

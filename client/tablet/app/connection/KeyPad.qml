pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design

// A field typed with on-screen keys, and the action that takes it.
Column {
    id: pad
    required property string keys
    required property string placeholder
    required property string action
    property int minimum: 1
    property int limit: 64
    property string typed
    property string shown: typed
    signal entered(string text)
    spacing: Tokens.space16
    Row {
        spacing: Tokens.space8
        Rectangle {
            width: pad.width - enter.width - parent.spacing
            height: Tokens.dp(56)
            color: Tokens.paper
            border.width: Tokens.hairline
            border.color: Tokens.ink
            InkText {
                anchors.fill: parent
                anchors.margins: Tokens.space12
                variant: "title"
                elide: Text.ElideLeft
                verticalAlignment: Text.AlignVCenter
                color: pad.typed ? Tokens.ink : Tokens.ink3
                text: pad.shown || pad.placeholder
            }
        }
        Button {
            id: enter
            height: parent.height
            variant: "primary"
            text: pad.action
            enabled: pad.typed.length >= pad.minimum
            onClicked: pad.entered(pad.shown)
        }
    }
    Grid {
        id: grid
        width: pad.width
        columns: 10
        spacing: Tokens.space8
        Repeater {
            model: [...pad.keys, "Delete"]
            Button {
                id: key
                required property string modelData
                width: (grid.width - (grid.columns - 1) * grid.spacing) / grid.columns
                height: Tokens.dp(56)
                leftPadding: 0
                rightPadding: 0
                text: modelData
                onClicked: pad.typed = key.text === "Delete" ? pad.typed.slice(0, -1)
                    : (pad.typed + key.text).slice(0, pad.limit)
            }
        }
    }
}

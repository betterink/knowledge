import QtQuick

// Section heading: tracked mono label and its [nn] count.
Row {
    id: heading
    property string text
    property int count
    spacing: Tokens.space8
    InkText {
        variant: "label"
        color: Tokens.ink2
        text: heading.text
    }
    InkText {
        variant: "label"
        color: Tokens.ink3
        text: "[" + String(heading.count).padStart(2, "0") + "]"
    }
}

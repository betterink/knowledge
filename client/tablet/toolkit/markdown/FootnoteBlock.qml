import QtQuick
import Ink.Design

// A footnote's number beside its text, both smaller than the page's.
Item {
    id: footnote
    required property var block
    required property BlockView view
    implicitHeight: label.implicitHeight
    baselineOffset: label.baselineOffset
    InkText {
        anchors.baseline: label.baseline
        variant: "small"
        color: label.color
        text: footnote.block.number
    }
    InlineLabel {
        id: label
        x: Tokens.space24
        width: footnote.width - x
        topPadding: Tokens.space4 / 2
        bottomPadding: Tokens.space4 / 2
        color: Tokens.ink2
        lineHeight: Tokens.dp(Tokens.type.small.size * 1.5)
        font: Qt.font({
            family: Tokens.type.documentBody.family,
            pixelSize: Math.round(Tokens.dp(Tokens.type.small.size))
        })
        inlines: footnote.block.inlines
        frames: footnote.block.frames ?? []
        view: footnote.view
    }
}

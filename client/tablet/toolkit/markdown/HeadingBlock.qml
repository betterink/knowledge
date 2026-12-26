import QtQuick
import Ink.Design

// Heading levels 1 to 6 on a 24, 20, 18, 16dp scale; Tokens has no heading roles.
InlineLabel {
    id: heading
    required property var block
    readonly property int level: Math.min(Math.max(heading.block.level, 1), 6)
    readonly property var sizes: [24, 20, 18, 16, 16, 16]
    inlines: heading.block.inlines
    frames: heading.block.frames ?? []
    topPadding: heading.level <= 2 ? Tokens.space24 : Tokens.space16
    bottomPadding: Tokens.space4
    color: heading.level === 6 ? Tokens.ink2 : Tokens.ink
    lineHeight: Tokens.dp(heading.sizes[heading.level - 1] * 1.5)
    font: Qt.font({
        family: Tokens.type.documentStrong.family,
        pixelSize: Math.round(Tokens.dp(heading.sizes[heading.level - 1])),
        weight: Tokens.type.documentStrong.weight
    })
}

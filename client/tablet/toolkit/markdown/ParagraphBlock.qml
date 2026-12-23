import QtQuick
import Ink.Design

InlineLabel {
    id: paragraph
    required property var block
    inlines: paragraph.block.inlines
    frames: paragraph.block.frames ?? []
    topPadding: Tokens.space8
    bottomPadding: Tokens.space8
}

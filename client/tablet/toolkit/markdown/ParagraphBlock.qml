import QtQuick
import Ink.Design

InlineLabel {
    id: paragraph
    required property var block
    inlines: paragraph.block.inlines
    topPadding: Tokens.space8
    bottomPadding: Tokens.space8
}

import QtQuick
import Ink.Design

// Wrapped inline content set in one Tokens.type role; tapped links go to the view.
InlineLayout {
    id: label
    required property MarkdownView view
    property string variant: "documentBody"
    color: Tokens.ink
    linkColor: Tokens.ink2
    highlightColor: Tokens.wash
    codeFamily: Tokens.type.meta.family
    font: Tokens.font(label.variant)
    lineHeight: Tokens.dp(Tokens.type[label.variant].leading)
    onLinkActivated: href => label.view.openLink(href)
}

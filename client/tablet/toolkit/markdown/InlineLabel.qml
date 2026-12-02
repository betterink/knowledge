import QtQuick
import Ink.Design

// Wrapped inline content set in one Tokens.type role; tapped links go to the view.
Text {
    id: label
    required property var inlines
    required property MarkdownView view
    property string variant: "body"
    color: Tokens.ink
    linkColor: Tokens.ink2
    font: Tokens.font(label.variant)
    wrapMode: Text.Wrap
    textFormat: Text.StyledText
    text: InlineText.styledText(label.inlines)
    onLinkActivated: href => label.view.openLink(href)
}

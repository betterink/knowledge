import QtQuick
import Ink.Design

// Wrapped inline content set in one Tokens.type role; tapped links go to the view.
Text {
    id: label
    required property var inlines
    required property MarkdownView view
    property string variant: "documentBody"
    readonly property var formatted: InlineText.format(label.inlines, Tokens.type.meta.family, Tokens.wash,
                                                       label.linkColor)
    color: Tokens.ink
    linkColor: Tokens.ink2
    font: Tokens.font(label.variant)
    lineHeightMode: Text.FixedHeight
    lineHeight: Tokens.dp(Tokens.type[label.variant].leading)
    wrapMode: Text.Wrap
    textFormat: label.formatted.rich ? Text.RichText : Text.StyledText
    text: label.formatted.text
    onLinkActivated: href => label.view.openLink(href)
}

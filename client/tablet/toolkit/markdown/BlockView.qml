import QtQuick

// What blocks may use of the view they are drawn in.
ListView {
    id: view
    // Host components by kind; they add to or replace builtins. Each gets required block and view.
    property var components: ({})
    property var builtins: ({})
    // The image URL for an embed block, or "" to show its placeholder.
    property var embedSource: embed => ""
    // kind is wikilink, tag or url. start is the wikilink's source offset, else -1.
    signal linkActivated(string kind, string value, int start)

    function componentFor(kind: string): Component {
        return view.components[kind] ?? view.builtins[kind] ?? view.builtins.unsupported
    }
    function openLink(href: string) {
        const link = InlineText.link(href)
        if (link.kind) view.linkActivated(link.kind, link.value, link.start)
    }
}

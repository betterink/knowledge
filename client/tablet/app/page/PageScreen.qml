pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Markdown
import Ink.Query

// One vault page, redrawn in place when its file changes.
Rectangle {
    id: screen
    required property WorkspaceStore store
    required property QueryClient client
    required property string path
    required property string label
    // Server base URL for embedded images; empty shows placeholders.
    required property string server
    // loading, failed, deleted, saved (offline copy) or shown.
    readonly property string status: {
        if (query.status === Query.Status.Error && query.httpStatus === 404) return "deleted"
        const unreachable = query.status === Query.Status.Error || query.fetchStatus === Query.FetchStatus.Paused
        if (query.data === undefined) return unreachable ? "failed" : "loading"
        return unreachable ? "saved" : "shown"
    }
    readonly property real barHeight: Tokens.dp(56)
    signal back()
    // A resolved wikilink's workspace node.
    signal pageOpened(var node)

    // Opens a wikilink by its raw text: [[Page#Heading|Alias]].
    function openLink(raw: string) {
        const destination = raw.split("|")[0].replace(/\\$/, "")
        const node = screen.store.linkTarget(screen.path, raw)
        if (node.path === screen.path) screen.scrollTo(destination.split("#")[1] ?? "")
        else if (node.format === "MARKDOWN") screen.pageOpened(node)
        else if (node.path) toast.show("This file can't be opened on the tablet yet.", null)
        else toast.show("There is no page named " + destination + ".", null)
    }
    // Opens a Base row's file.
    function openRow(path: string) {
        const node = screen.store.file(path)
        if (node.format === "MARKDOWN") screen.pageOpened(node)
        else toast.show("This file can't be opened on the tablet yet.", null)
    }
    // Puts this page's heading with that text at the top.
    function scrollTo(heading: string) {
        const index = markdown.blocks.findIndex(block => block.kind === "heading"
                                                && block.inlines.map(inline => inline.text ?? "").join("") === heading)
        if (index >= 0) markdown.positionViewAtIndex(index, ListView.Beginning)
    }
    // Embed to image URL; re-resolves when the workspace changes.
    function imageSources(workspace: string): var {
        return embed => {
            const node = screen.store.linkTarget(screen.path, embed.raw)
            const image = node.format === "IMAGE_PNG" || node.format === "IMAGE_JPG"
            const files = screen.server.replace(/\/$/, "") + "/v1/files/"
            return image && screen.server ? files + node.path.split("/").map(encodeURIComponent).join("/") : ""
        }
    }

    color: Tokens.paper
    Query {
        id: query
        client: screen.client
        key: ["file", screen.path]
    }
    Item {
        id: bar
        width: screen.width
        height: screen.barHeight
        IconButton {
            id: backButton
            x: Tokens.space8
            anchors.verticalCenter: bar.verticalCenter
            text: "Back"
            icon.name: "chevron-right"
            rotation: 180
            onClicked: screen.back()
        }
        InkText {
            anchors.left: backButton.right
            anchors.leftMargin: Tokens.space8
            anchors.right: syncLabel.left
            anchors.rightMargin: Tokens.space16
            anchors.verticalCenter: bar.verticalCenter
            variant: "navStrong"
            text: screen.label
        }
        InkText {
            id: syncLabel
            anchors.right: bar.right
            anchors.rightMargin: Tokens.space16
            anchors.verticalCenter: bar.verticalCenter
            variant: "meta"
            color: Tokens.ink2
            text: screen.status === "saved" ? "OFFLINE · SAVED COPY" : ""
        }
    }
    Rule {
        id: barRule
        y: screen.barHeight
        width: screen.width
    }
    MarkdownView {
        id: markdown
        anchors.top: barRule.bottom
        anchors.bottom: screen.bottom
        width: screen.width
        visible: screen.status === "shown" || screen.status === "saved"
        blocks: query.data ?? []
        embedSource: screen.imageSources(screen.store.name)
        components: ({ baseEmbed: baseEmbed })
        onLinkActivated: (kind, value) => {
            if (kind === "wikilink") screen.openLink(value)
        }
    }
    Component {
        id: baseEmbed
        BaseBlock {
            client: screen.client
            host: screen.path
            onRowOpened: path => screen.openRow(path)
        }
    }
    InkText {
        anchors.centerIn: markdown
        visible: !markdown.visible
        color: Tokens.ink3
        text: ({ loading: "Loading…", failed: "Couldn't load this page.", deleted: "This page was deleted." })[screen.status] ?? ""
    }
    Connections {
        target: markdown
        function onBlocksChanged() {
            console.info("Page shown:", screen.path, markdown.count, "blocks")
        }
    }
    Toast {
        id: toast
        parent: screen
    }
}

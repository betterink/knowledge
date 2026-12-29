pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Markdown
import Ink.Query
import "blocks.js" as Blocks

// One vault page, redrawn in place when its file changes.
Rectangle {
    id: screen
    required property WorkspaceStore store
    required property QueryClient client
    required property FileInkStates fileInkStates
    required property PageDrawings drawings
    required property WorkareaState workarea
    required property string path
    required property string label
    // Server base URL for embedded images; empty shows placeholders.
    required property string server
    property var crumbs: [{ text: screen.label, value: screen.path }]
    property real historyInset: 0
    // loading, failed, deleted, saved (offline copy) or shown.
    readonly property string status: {
        if (query.status === Query.Status.Error && query.httpStatus === 404) return "deleted"
        const unreachable = query.status === Query.Status.Error || query.fetchStatus === Query.FetchStatus.Paused
        if (query.data === undefined) return unreachable ? "failed" : "loading"
        return unreachable ? "saved" : "shown"
    }
    // The file drawn; a newer revision waits for the pen to lift.
    property var file
    // Strokes on a revision this one cannot be reached from.
    readonly property int unplaced: pageInk.inkStore.strokeCount - pageInk.strokeCount
    // Open edits, as text so an unrelated change redraws nothing.
    readonly property string waiting: JSON.stringify(
        pageInk.inkStore.edits.filter(edit => edit.state === "open").map(
            edit => ({ id: edit.id, placedOn: edit.placedOn, ranges: edit.proposals[0].replacements })))
    // Their ranges on the shown revision, each named edit:index.
    readonly property var marks: [].concat(
        ...JSON.parse(screen.waiting).filter(edit => edit.placedOn === screen.file?.hash).map(
            edit => edit.ranges.map((range, index) => ({
                id: edit.id + ":" + index, start: range.start, end: range.end
            })))).sort((a, b) => a.start - b.start)
    // The blocks drawn under the title.
    readonly property alias blocks: markdown.blocks
    readonly property alias scrolling: markdown.moving
    readonly property alias conversion: conversion
    readonly property alias inkStore: pageInk.inkStore
    readonly property alias drawing: pageInk.drawing
    readonly property real textWidth: Math.max(0, Math.min(screen.columns.text, screen.width - 2 * Tokens.pagePad))
    readonly property var columns: ({
        [WorkareaState.Columns.Portrait]: Tokens.columns.portrait,
        [WorkareaState.Columns.Landscape]: Tokens.columns.landscape,
        [WorkareaState.Columns.Narrow]: Tokens.columns.narrow
    })[screen.workarea.columns]
    // The drawing embed that shows its controls, by block ID.
    property string selectedEmbed
    // A resolved wikilink's workspace node.
    signal pageOpened(var node)
    // The writer asked to edit an embedded drawing.
    signal drawingOpened(PageDrawing drawing)
    signal folderOpened(string path)

    // Asks how the revisions ink is still placed on reach the newest one.
    function trace(hash: string): bool {
        const from = pageInk.inkStore.outstanding().filter(placed => placed !== hash)
        changes.key = from.length ? ["changes", screen.path, ...from] : []
        return from.length > 0
    }
    // Moves the ink onto the newest revision and shows it.
    function adopt() {
        const next = query.data
        if (!next || !screen.visible || pageInk.drawing) return
        const behind = screen.trace(next.hash)
        const steps = changes.data?.hash === next.hash ? changes.data.transformations : null
        // Text waits for its ink only while an answer can still come.
        if (screen.file && behind && !steps && changes.fetchStatus === Query.FetchStatus.Fetching) return
        // Ink already on the newest revision stays there.
        steps?.filter(step => step.from !== next.hash)
            .forEach(step => pageInk.inkStore.rebase(step.from, step.to, step.splices, step.applied))
        // Assigning the same file does not redraw it.
        screen.file = screen.file?.hash === next.hash ? screen.file : next
        screen.trace(next.hash)
    }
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
                                                && Blocks.plainText(block) === heading)
        if (index >= 0) markdown.positionViewAtIndex(index, ListView.Beginning)
    }
    // Scrolls the first waiting edit into view.
    function review() {
        const mark = screen.marks[0]
        const line = markdown.markPlaces[mark?.id]?.first
        if (!mark || (line?.top >= 0 && line.bottom <= markdown.height)) return
        const index = Math.max(0, markdown.model.filter(block => block.start <= mark.start).length - 1)
        markdown.positionViewAtIndex(index, ListView.Center)
        const item = markdown.itemAtIndex(index)
        const beyond = (item?.height ?? 0) - markdown.height
        if (beyond <= 0) return
        // Centring a taller block can leave the edit out.
        const block = markdown.model[index]
        const at = item.height * (mark.start - block.start) / (block.end - block.start)
        markdown.contentY = item.y + Math.max(0, Math.min(beyond, at - markdown.height / 2))
    }
    // Core's ID for the file; looked up again when the workspace changes.
    function fileId(workspace: string): string {
        return screen.store.file(screen.path).id ?? ""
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

    // The drawing an embed names, or empty; looked up again when the workspace changes.
    function drawingPath(raw: string, workspace: string): string {
        const node = screen.store.linkTarget(screen.path, raw)
        return node.format === "EXCALIDRAW" ? node.path : ""
    }

    color: Tokens.paper
    Component.onCompleted: screen.adopt()
    onVisibleChanged: screen.adopt()
    // Later, as adopting moves edits itself.
    onWaitingChanged: Qt.callLater(screen.adopt)
    Query {
        id: query
        client: screen.client
        key: ["file", screen.path]
        onDataChanged: screen.adopt()
    }
    Query {
        id: changes
        client: screen.client
        onStateChanged: screen.adopt()
    }
    Item {
        id: header
        width: screen.width
        height: Tokens.headerHeight
        Breadcrumb {
            anchors.left: header.left
            anchors.leftMargin: screen.historyInset + Tokens.space8
            anchors.right: syncLabel.left
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: header.verticalCenter
            segments: screen.crumbs
            onActivated: value => screen.folderOpened(value)
        }
        InkText {
            id: syncLabel
            anchors.right: contextButton.left
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: header.verticalCenter
            variant: "meta"
            color: Tokens.ink2
            text: [
                pageInk.inkStore.writable ? "" : "PEN OFF",
                markdown.visible && screen.unplaced ? "[" + String(screen.unplaced).padStart(2, "0") + "] STROKES NOT PLACED" : "",
                screen.status === "saved" ? "OFFLINE · SAVED COPY" : ""
            ].filter(Boolean).join(" · ")
        }
        IconButton {
            id: contextButton
            anchors.right: header.right
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: header.verticalCenter
            text: "Context panel"
            icon.name: "panel-right"
            checked: screen.workarea.contextOpen
            onClicked: screen.workarea.toggleContext()
        }
    }
    Rule {
        id: headerRule
        y: header.height
        width: screen.width
    }
    MarkdownView {
        id: markdown
        anchors.top: headerRule.bottom
        anchors.bottom: screen.bottom
        width: screen.width
        leftMargin: Tokens.pagePad
        rightMargin: markdown.width - Tokens.pagePad - screen.textWidth
        // Ink draws only while the block it is anchored to is loaded.
        cacheBuffer: Math.max(320, pageInk.inkReach)
        // Leaves room to write below the text and ink.
        room: pageInk.inkBelow + markdown.height * 2 / 3
        visible: screen.status === "shown" || screen.status === "saved"
        marks: screen.marks
        // Drops a leading H1 that repeats the title above.
        blocks: {
            const blocks = screen.file?.blocks ?? []
            const first = blocks[0]
            const repeated = first?.kind === "heading" && first.level === 1 && Blocks.plainText(first) === screen.label
            return repeated ? blocks.slice(1) : blocks
        }
        embedSource: screen.imageSources(screen.store.name)
        components: ({ baseEmbed: baseEmbed, embed: embed })
        onLinkActivated: (kind, value) => {
            if (kind === "wikilink") screen.openLink(value)
        }
        header: InkText {
            width: screen.textWidth
            bottomPadding: Tokens.space8
            variant: "h1"
            lineHeightMode: Text.FixedHeight
            lineHeight: Tokens.dp(Tokens.type.h1.leading)
            wrapMode: Text.Wrap
            text: screen.label
        }
        TapHandler {
            onTapped: screen.selectedEmbed = ""
        }
        // The writing margin's rule scrolls with the page.
        Rule {
            id: marginRule
            parent: markdown.contentItem
            vertical: true
            x: screen.textWidth + screen.columns.gutter / 2
            y: markdown.originY - markdown.topMargin
            height: Math.max(markdown.contentHeight + markdown.topMargin + markdown.bottomMargin, markdown.height)
        }
    }
    // Beside the view, so its pictures lack the bars.
    Item {
        anchors.fill: markdown
        visible: markdown.visible
        clip: true
        Repeater {
            model: screen.marks
            Rectangle {
                id: bar
                required property var modelData
                readonly property var place: markdown.markPlaces[bar.modelData.id]
                x: markdown.leftMargin + marginRule.x + (marginRule.width - bar.width) / 2
                y: bar.place?.top ?? 0
                width: Tokens.space4
                height: (bar.place?.bottom ?? 0) - bar.y
                color: Tokens.ink
            }
        }
    }
    PageInk {
        id: pageInk
        anchors.fill: markdown
        visible: markdown.visible
        view: markdown
        workarea: screen.workarea
        pen: screen.workarea.pen
        eraser: screen.workarea.eraser
        inkStore: screen.fileInkStates.forFile(screen.fileId(screen.store.name))
        path: screen.path
        source: screen.file?.source ?? ""
        sourceHash: screen.file?.hash ?? ""
        onDrawingChanged: screen.adopt()
        onInkStoreChanged: screen.adopt()
    }
    PageConversion {
        id: conversion
        inkStore: pageInk.inkStore
        evidence: pageInk.evidence
        notePath: screen.path
        sourceHash: pageInk.sourceHash
        onLeftOut: groups => toast.show((groups === 1 ? "1 mark wasn't sent." : groups + " marks weren't sent.")
                                        + " Scroll until you see all of your ink, then tap Convert again.", null)
    }
    Component {
        id: baseEmbed
        BaseBlock {
            client: screen.client
            host: screen.path
            onRowOpened: path => screen.openRow(path)
        }
    }
    Component {
        id: embed
        PageEmbed {
            id: slot
            drawings: screen.drawings
            host: screen.path
            path: screen.drawingPath(slot.block.raw, screen.store.name)
            tappable: screen.workarea.tool === WorkareaState.Tool.Pointer
            selected: slot.tappable && screen.selectedEmbed === slot.block.id
            onPicked: screen.selectedEmbed = slot.block.id
            onOpened: drawing => screen.drawingOpened(drawing)
            onNoticeMade: notice => pageInk.covers = [...pageInk.covers.filter(cover => cover), notice]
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

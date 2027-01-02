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
        pageInk.inkStore.edits.filter(edit => edit.state === "open").map(edit => ({
            id: edit.id, placedOn: edit.placedOn, unreviewed: screen.strikes(edit), proposals: edit.proposals.map(
                each => ({ id: each.id, label: each.label, replacements: each.replacements }))
        })))
    readonly property var placed: JSON.parse(screen.waiting).filter(
        edit => edit.placedOn === screen.file?.hash && !edit.unreviewed)
    // Their ranges on the shown revision, each named edit:index.
    readonly property var marks: [].concat(
        ...screen.placed.map(edit => edit.proposals[0].replacements.map((range, index) => ({
            id: edit.id + ":" + index, edit: edit.id, start: range.start, end: range.end
        })))).sort((a, b) => a.start - b.start)
    // The IDs of the marked edits in source order.
    readonly property var queue: [...new Set(screen.marks.map(mark => mark.edit))]
    // The mark the menu is open at; null for none.
    property var focused: null
    // The ID of its edit; empty for none.
    readonly property string focusedEdit: screen.focused?.edit ?? ""
    // Its line is scrolled to once it is drawn.
    property bool seeking
    // Proposal IDs of accepted edits by edit ID, sent when the menu closes.
    property var held: ({})
    // The marked edits still to decide.
    readonly property var undecided: screen.queue.filter(edit => !screen.held[edit])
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

    // Whether an edit only deletes struck text.
    function strikes(edit: var): bool {
        return edit.proposals.length === 1 && edit.contributors.some(
            member => pageInk.inkStore.strikes.some(strike => strike.groupId === member.id))
    }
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
        if (steps) changes.data.unavailable.forEach(from => pageInk.inkStore.strand(from))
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
    // Opens the first undecided edit's menu, or closes the open one.
    function review() {
        screen.show(menu.visible ? "" : screen.undecided[0] ?? "")
    }
    // The mark a tap at a point in the view means, by its text or its bar.
    function markAt(at: point): string {
        const text = markdown.markAt(at)
        if (text || Math.abs(at.x - gutter.middle) > Tokens.target / 2) return text
        return screen.marks.reduce((nearest, mark) => {
            const place = markdown.markPlaces[mark.id]
            const away = place ? Math.max(place.top - at.y, at.y - place.bottom, 0) : Infinity
            return away < nearest.away ? { id: mark.id, away: away } : nearest
        }, { id: "", away: Tokens.space8 }).id
    }
    function tap(at: point): bool {
        const inside = menu.visible && menu.contains(menu.mapFromItem(markdown, at))
        return inside || screen.choose(screen.markAt(at))
    }
    // Moves the menu to a mark's edit, else closes it; false when it did neither.
    function choose(id: string): bool {
        if (menu.settling) return true
        const open = menu.visible
        const mark = screen.marks.find(mark => mark.id === id)
        screen.openAt(open && mark?.edit === screen.focusedEdit ? null : mark)
        return open || !!mark
    }
    // The undecided edit after the open one; empty when it is the last.
    function following(): string {
        const next = screen.undecided[menu.position % menu.count]
        return next === screen.focusedEdit ? "" : next
    }
    function accept(proposalId: string) {
        const next = screen.following()
        screen.held = Object.assign({}, screen.held, { [screen.focusedEdit]: proposalId })
        screen.show(next)
    }
    function reject() {
        const edit = screen.focusedEdit
        // First, as a dismissed edit closes its menu.
        screen.show(screen.following())
        screen.inkStore.dismiss(edit)
    }
    function undo() {
        const held = Object.assign({}, screen.held)
        delete held[screen.focusedEdit]
        screen.held = held
    }
    // Accepts every undecided edit with one reading and stops at the first with several.
    function acceptAll() {
        const plain = screen.placed.filter(edit => edit.proposals.length === 1 && screen.undecided.includes(edit.id))
        screen.held = Object.assign({}, screen.held, ...plain.map(edit => ({ [edit.id]: edit.proposals[0].id })))
        screen.show(screen.undecided[0] ?? "")
    }
    // Sends the accepted edits in one request, so the note changes once.
    function write() {
        const held = screen.held
        if (Object.keys(held).length === 0) return
        screen.held = ({})
        screen.inkStore.applyAll(held)
    }
    // Scrolls a mark's line into view; false until it is drawn.
    function reach(id: string): bool {
        const line = markdown.markPlaces[id]?.first
        if (line?.top < 0 || line?.bottom > markdown.height)
            markdown.contentY = Math.max(markdown.originY - markdown.topMargin,
                                         markdown.contentY + (line.top + line.bottom - markdown.height) / 2)
        return !!line
    }
    // Opens the menu at an edit's first mark; none closes it.
    function show(edit: string) {
        screen.openAt(screen.marks.find(mark => mark.edit === edit))
    }
    // Opens the menu at a mark in view; none closes it.
    function openAt(mark: var) {
        screen.focused = mark ?? null
        screen.seeking = false
        if (!mark) return
        const host = markdown.blocks.filter(block => block.start <= mark.start).sort((a, b) => b.start - a.start)[0]
        // A footnote in the margin is beside its reference.
        const start = markdown.roomy && host?.kind === "footnote" ? host.reference : mark.start
        const index = Math.max(0, markdown.model.filter(block => block.start <= start).length - 1)
        // A range over several blocks starts in its first one.
        const several = markdown.blocks.some(block => block.start > mark.start && block.start < mark.end)
        screen.seeking = (several && !markdown.itemAtIndex(index)) || !screen.reach(mark.id)
        if (screen.seeking) markdown.positionViewAtIndex(index, ListView.Center)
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
    Component.onDestruction: screen.write()
    onFocusedEditChanged: if (!screen.focusedEdit) screen.write()
    // Before the ink of the new path takes its place.
    onPathChanged: screen.focused = null
    onVisibleChanged: {
        if (!screen.visible) screen.focused = null
        screen.adopt()
    }
    onWaitingChanged: {
        if (!JSON.parse(screen.waiting).some(edit => edit.id === screen.focusedEdit)) screen.focused = null
        // Later, as adopting moves edits itself.
        Qt.callLater(screen.adopt)
    }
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
            anchors.right: acceptAll.visible ? acceptAll.left : contextButton.left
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
        Button {
            id: acceptAll
            anchors.right: contextButton.left
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: header.verticalCenter
            visible: menu.visible && screen.undecided.length >= 3
            text: "Accept all"
            // A palm here during a stroke does nothing.
            onClicked: if (!pageInk.drawing) screen.acceptAll()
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
        focusedMark: screen.focused?.id ?? ""
        onMarkPlacesChanged: if (screen.seeking) screen.seeking = !screen.reach(markdown.focusedMark)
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
        onMarkTapped: id => {
            if (!pageInk.drawing) screen.choose(id)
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
            onTapped: eventPoint => {
                screen.selectedEmbed = ""
                const at = markdown.mapFromItem(markdown.contentItem, eventPoint.position)
                // A palm here during a stroke does nothing.
                if (!pageInk.drawing && !markdown.markAt(at)) screen.tap(at)
            }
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
        id: gutter
        readonly property real middle: markdown.leftMargin + marginRule.x + marginRule.width / 2
        anchors.fill: markdown
        visible: markdown.visible
        clip: true
        Repeater {
            model: screen.marks
            Rectangle {
                id: bar
                required property var modelData
                readonly property var place: markdown.markPlaces[bar.modelData.id]
                readonly property bool held: !!screen.held[bar.modelData.edit]
                x: gutter.middle - bar.width / 2
                y: bar.place?.top ?? 0
                width: bar.modelData.edit === screen.focusedEdit ? Tokens.dp(10) : Tokens.space4
                height: (bar.place?.bottom ?? 0) - bar.y
                // An undecided edit on the same line shows over it.
                z: bar.held ? 0 : 1
                color: bar.held ? Tokens.ink3 : Tokens.ink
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
        covers: [menu]
        lifted: (at, still) => still && screen.tap(at)
        // Sends accepted edits, which an erasure would drop.
        onChanging: screen.show("")
        onDrawingChanged: screen.adopt()
        onInkStoreChanged: screen.adopt()
    }
    EditMenu {
        id: menu
        // Where its range starts; none while that line is not laid out.
        readonly property var line: markdown.markPlaces[markdown.focusedMark]?.first
        readonly property real gap: Tokens.dp(6)
        readonly property real below: (menu.line?.bottom ?? 0) + menu.gap
        readonly property real edge: Math.min(markdown.width, markdown.leftMargin + screen.textWidth
                                              + screen.columns.gutter + screen.columns.margin)
        visible: markdown.visible && menu.line?.bottom > 0 && menu.line.top < markdown.height
        x: Math.round(Math.max(markdown.leftMargin, Math.min(menu.line?.left ?? 0, menu.edge - menu.width)))
        y: markdown.y + Math.round(menu.below + menu.height <= markdown.height
                                   ? menu.below : Math.max(0, (menu.line?.top ?? 0) - menu.gap - menu.height))
        edit: screen.placed.find(edit => edit.id === screen.focusedEdit) ?? null
        removed: menu.replacements.map(range => pageInk.source.slice(range.start, range.end))
        held: screen.held[screen.focusedEdit] ?? ""
        position: screen.undecided.indexOf(screen.focusedEdit) + 1
        count: screen.undecided.length
        onAccepted: proposalId => screen.accept(proposalId)
        onRejected: screen.reject()
        onUndone: screen.undo()
    }
    PageConversion {
        id: conversion
        inkStore: pageInk.inkStore
        evidence: pageInk.evidence
        notePath: screen.path
        sourceHash: pageInk.sourceHash
        source: pageInk.source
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

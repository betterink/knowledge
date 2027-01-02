pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design
import Ink.Strokes
import Ink.Query
import "../page/blocks.js" as Blocks

// Links, outline and changes of the shown page.
Item {
    id: panel
    required property WorkspaceStore store
    required property QueryClient client
    required property ConflictStore conflictStore
    required property string path
    // The blocks the shown page draws.
    required property var blocks
    // The shown page's ink; null with no page.
    required property InkStore inkStore
    // Its edits accepted but not sent, as keys.
    required property var held
    // IDs of its edits marked on the page.
    required property var queue
    // The pen is down on the shown page.
    required property bool drawing
    enum Tab { Backlinks, Outgoing, Outline, Changes }
    property int tab: ContextPanel.Tab.Backlinks
    readonly property real inset: Tokens.dp(20)
    readonly property bool scrolling: (body.item as Flickable)?.moving ?? false
    readonly property var headings: panel.blocks.filter(block => block.kind === "heading")
    readonly property var conflicts: changes.data?.conflicts ?? []
    // The conflict under review; empty lists them.
    property string reviewing
    readonly property var backlinks: panel.linking(panel.store.name)
    readonly property var outgoing: panel.linked(panel.store.name)
    // Edits waiting for a decision.
    readonly property int undecided: panel.inkStore?.edits.filter(
        edit => edit.state === "open" && !panel.held[edit.id]).length ?? 0
    // Header order; a zero count shows the empty text, except in Changes.
    readonly property var tabs: [
        { tab: ContextPanel.Tab.Backlinks, name: "Backlinks", icon: "link-2", count: panel.backlinks.length,
          body: backlinksBody, empty: "No pages link here." },
        { tab: ContextPanel.Tab.Outgoing, name: "Outgoing links", icon: "arrow-up-right", count: panel.outgoing.length,
          body: outgoingBody, empty: "This page links to no other pages." },
        { tab: ContextPanel.Tab.Outline, name: "Outline", icon: "list", count: panel.headings.length,
          body: outlineBody, empty: "This page has no headings." },
        { tab: ContextPanel.Tab.Changes, name: "Changes", icon: "git-compare",
          count: panel.conflicts.length + panel.undecided, body: panel.reviewing ? reviewBody : changesBody, empty: "" }
    ]
    readonly property var current: panel.tabs.find(item => item.tab === panel.tab)
    signal closeRequested()
    signal headingChosen(string heading)
    signal editChosen(string id)
    signal pageOpened(var node)

    onPathChanged: panel.reviewing = ""
    onConflictsChanged: if (!panel.conflicts.includes(panel.reviewing)) panel.reviewing = ""

    Query {
        id: changes
        client: panel.client
        key: panel.visible && panel.path ? ["changes", panel.path] : []
    }

    // The pages linking here; re-reads when the workspace changes.
    function linking(workspace: string): var {
        return panel.store.backlinks(panel.path)
    }

    // The page's linked files; re-reads when the workspace changes.
    function linked(workspace: string): var {
        return panel.store.outgoing(panel.path)
    }

    // One tappable line under a Wash rule.
    component Entry: T.AbstractButton {
        id: entry
        required property int index
        property real indent
        height: Tokens.target
        leftPadding: panel.inset + entry.indent
        rightPadding: panel.inset
        background: Rectangle {
            color: entry.down ? Tokens.wash : Tokens.paper
            Rule {
                visible: entry.index > 0
                width: entry.width
                color: Tokens.wash
            }
        }
        contentItem: InkText {
            variant: "nav"
            verticalAlignment: Text.AlignVCenter
            text: entry.text
        }
    }
    component Entries: ListView {
        clip: true
        topMargin: Tokens.space8
        boundsBehavior: Flickable.StopAtBounds
        boundsMovement: Flickable.StopAtBounds
        pixelAligned: true
    }

    Row {
        Repeater {
            model: panel.tabs
            T.AbstractButton {
                id: tabButton
                required property var modelData
                width: close.x / panel.tabs.length
                height: Tokens.headerHeight
                text: tabButton.modelData.name + ", " + tabButton.modelData.count
                checked: tabButton.modelData.tab === panel.tab
                onClicked: panel.tab = tabButton.modelData.tab
                background: Rectangle {
                    color: tabButton.down || tabButton.checked ? Tokens.wash : Tokens.paper
                }
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent
                        spacing: Tokens.dp(6)
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: Math.round(Tokens.dp(18))
                            name: tabButton.modelData.icon
                        }
                        InkText {
                            anchors.verticalCenter: parent.verticalCenter
                            variant: "meta"
                            color: Tokens.ink3
                            text: tabButton.modelData.count
                        }
                    }
                }
            }
        }
    }
    IconButton {
        id: close
        x: panel.width - width - Tokens.space4
        y: (Tokens.headerHeight - height) / 2
        text: "Close panel"
        icon.name: "x"
        onClicked: panel.closeRequested()
    }
    Rule {
        y: Tokens.headerHeight
        width: panel.width
    }
    InkText {
        x: panel.inset
        y: Tokens.headerHeight + Tokens.space16
        width: panel.width - 2 * panel.inset
        visible: !body.active
        color: Tokens.ink3
        wrapMode: Text.Wrap
        text: panel.current.empty
    }
    Loader {
        id: body
        y: Tokens.headerHeight + Tokens.hairline
        width: panel.width
        height: panel.height - y
        active: panel.current.count > 0 || panel.current.tab === ContextPanel.Tab.Changes
        sourceComponent: panel.current.body
    }
    Component {
        id: outlineBody
        Entries {
            id: outline
            readonly property real topLevel: Math.min(...panel.headings.map(block => block.level))
            model: panel.headings
            delegate: Entry {
                id: heading
                required property var modelData
                width: outline.width
                indent: (heading.modelData.level - outline.topLevel) * Tokens.dp(16)
                text: Blocks.plainText(heading.modelData)
                onClicked: panel.headingChosen(heading.text)
            }
        }
    }
    Component {
        id: changesBody
        ChangesList {
            inkStore: panel.inkStore
            undecided: panel.undecided
            queue: panel.queue
            drawing: panel.drawing
            client: panel.client
            conflicts: panel.conflicts
            inset: panel.inset
            onConflictChosen: id => panel.reviewing = id
            onEditChosen: id => panel.editChosen(id)
        }
    }
    Component {
        id: reviewBody
        ConflictReview {
            client: panel.client
            store: panel.conflictStore
            conflictId: panel.reviewing
            inset: panel.inset
            onCloseRequested: panel.reviewing = ""
        }
    }
    Component {
        id: backlinksBody
        Entries {
            id: mentions
            model: panel.backlinks
            header: Item {
                width: mentions.width
                height: heading.height + Tokens.space16
                SectionHeading {
                    id: heading
                    x: panel.inset
                    y: Tokens.space8
                    text: "Linked mentions"
                    count: panel.backlinks.reduce((sum, page) => sum + page.mentions.length, 0)
                }
            }
            delegate: Entry {
                id: source
                required property var modelData
                width: mentions.width
                rightPadding: panel.inset + times.width + Tokens.space8
                text: source.modelData.label
                onClicked: panel.pageOpened(source.modelData)
                InkText {
                    id: times
                    x: source.width - panel.inset - width
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "meta"
                    color: Tokens.ink3
                    text: source.modelData.mentions.length
                }
            }
        }
    }
    Component {
        id: outgoingBody
        Entries {
            id: links
            model: panel.outgoing
            delegate: Entry {
                id: link
                required property var modelData
                width: links.width
                text: link.modelData.label
                onClicked: panel.pageOpened(link.modelData)
            }
        }
    }
}

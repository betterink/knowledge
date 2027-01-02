pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design
import Ink.Query
import Ink.Strokes

// Conflicts and edits to decide on, then ink to convert again and ink still waiting.
Flickable {
    id: changes
    required property InkStore inkStore
    // Edits waiting for a decision.
    required property int undecided
    // IDs of the edits marked on the page.
    required property var queue
    // The pen is down, so a palm decides nothing.
    required property bool drawing
    required property QueryClient client
    // IDs of the note's open conflicts.
    required property var conflicts
    required property real inset
    // In note order; IDs settle edits on one line.
    readonly property var edits: [...(changes.inkStore?.edits ?? [])].sort(
        (a, b) => changes.startLine(a) - changes.startLine(b) || (a.id < b.id ? -1 : 1))
    readonly property var groups: changes.inkStore?.groups ?? []
    // Strings compare by value, so unrelated ink holds up no tap.
    readonly property string review: JSON.stringify(
        changes.edits.filter(edit => edit.state === "open" || edit.state === "applying")
            .map(edit => Object.assign({ marked: changes.queue.includes(edit.id) }, edit)))
    readonly property string again: JSON.stringify(changes.outdatedRows().concat(changes.closedRows()))
    readonly property int converting: changes.groups.filter(group => group.phase === "queued").length
    readonly property int unsent: changes.groups.filter(group => group.phase === "drafting" && !group.refusal).length
    readonly property real rowWidth: changes.width - 2 * changes.inset
    // The list just moved, so a double tap acts once.
    readonly property alias settling: settle.running
    readonly property var reasons: ({
        spent: "Another choice for this ink is already in the note.",
        stale: "The note changed after this ink was read.",
        conflict: "This text was also changed somewhere else, so the edit was not applied.",
        dismissed: "The note's own text was kept instead of this edit.",
        superseded: "This ink changed after it was read.",
        textDeleted: "The text under this ink was deleted. Draw it again to convert it.",
        textRewritten: "The text under this ink was rewritten. Draw it again to convert it.",
        unresolved: "This ink couldn't be read as an edit.",
        unsupported_target: "This part of the note can't be edited with ink.",
        incompatible_operation: "This mark doesn't fit the text it was drawn on.",
        unknown_candidate: "The text this ink points at wasn't found."
    })

    signal conflictChosen(string id)
    // A waiting edit to decide on the page, by ID.
    signal editChosen(string id)

    function startLine(edit: var): int {
        return edit.proposals[0].hunks[0]?.startLine ?? 0
    }
    // Edits core can no longer apply, as convert-again rows.
    function outdatedRows(): var {
        const retryable = member => changes.groups.some(group => group.id === member.id && group.retryable)
        return changes.edits.filter(edit => edit.state === "outdated").map(edit => ({
            proposals: edit.proposals, members: edit.contributors, reason: changes.reasons[edit.reason],
            // Another applied edit may have taken all its ink.
            retryable: edit.contributors.length > 0 && edit.contributors.every(retryable)
        }))
    }
    // Groups left without an edit, as convert-again rows.
    function closedRows(): var {
        const inEdit = (group, state) => changes.edits.some(
            edit => edit.state === state && edit.contributors.some(member => member.id === group.id))
        const reason = group => {
            if (group.refusal) return "The server refused this ink (" + (group.refusal.message || group.refusal.status)
                + "). Tap Convert to send it again."
            if (group.phase === "delivered") return inEdit(group, "dismissed") ? "You rejected the edit for this ink."
                : "No edit is left for this ink."
            return changes.reasons[group.reason ?? group.phase] ?? group.reason
        }
        return changes.groups.filter(group => (group.retryable || group.refusal || group.phase === "stale")
                                     && !inEdit(group, "outdated")).map(group => ({
            proposals: [], members: [group], retryable: group.retryable, reason: reason(group)
        }))
    }
    function retry(members: var) {
        for (const member of members) changes.inkStore.retry(member.id, member.revision)
    }

    contentHeight: column.height + 2 * Tokens.space16
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    pixelAligned: true
    onInkStoreChanged: changes.contentY = 0
    onReviewChanged: settle.restart()
    onAgainChanged: settle.restart()

    component Line: InkText {
        width: changes.rowWidth
        variant: "nav"
        wrapMode: Text.Wrap
    }
    component Source: Line {
        id: source
        required property var lines
        visible: source.lines.length > 0
        text: source.lines.map(line => line.replace(/\r?\n$/, "")).join("\n")
    }
    // A proposal's choice label over its removed and added lines.
    component Preview: Column {
        id: preview
        required property var proposal
        spacing: Tokens.space12
        Line {
            visible: text !== ""
            variant: "small"
            color: Tokens.ink2
            text: preview.proposal.label
        }
        Repeater {
            model: preview.proposal.hunks
            Column {
                id: hunk
                required property var modelData
                spacing: Tokens.space4
                Source {
                    lines: hunk.modelData.before
                    color: Tokens.removed
                    struck: true
                }
                Source {
                    lines: hunk.modelData.after
                    color: Tokens.added
                    underlined: true
                }
            }
        }
    }
    component Section: Column {
        id: section
        property alias text: heading.text
        property alias count: heading.count
        spacing: Tokens.space16
        SectionHeading {
            id: heading
        }
    }
    component Entry: Column {
        id: entry
        required property int index
        spacing: Tokens.space12
        Rule {
            visible: entry.index > 0
            width: changes.rowWidth
        }
    }

    Column {
        id: column
        x: changes.inset
        y: Tokens.space16
        spacing: Tokens.space32
        Section {
            text: "Conflicts"
            count: changes.conflicts.length
            visible: changes.conflicts.length > 0
            Repeater {
                model: changes.conflicts
                T.AbstractButton {
                    id: disputed
                    required property string modelData
                    width: changes.rowWidth
                    height: Tokens.target
                    text: conflict.data?.proposed.trim().split("\n")[0] || "Conflicting edit"
                    background: Rectangle {
                        color: disputed.down ? Tokens.wash : Tokens.paper
                    }
                    contentItem: InkText {
                        variant: "nav"
                        verticalAlignment: Text.AlignVCenter
                        text: disputed.text
                    }
                    onClicked: changes.conflictChosen(disputed.modelData)
                    Query {
                        id: conflict
                        client: changes.client
                        key: ["conflict", disputed.modelData]
                    }
                }
            }
        }
        Section {
            text: "To review"
            count: changes.undecided
            visible: reviews.count > 0
            Repeater {
                id: reviews
                model: JSON.parse(changes.review)
                Entry {
                    id: edit
                    required property var modelData
                    readonly property bool open: edit.modelData.state === "open"
                    readonly property bool choice: edit.open && edit.modelData.proposals.length > 1
                    T.AbstractButton {
                        id: row
                        width: changes.rowWidth
                        height: Math.max(Tokens.target, row.implicitContentHeight)
                        enabled: edit.open && edit.modelData.marked
                        text: "Show on page"
                        background: Rectangle {
                            color: row.down ? Tokens.wash : Tokens.paper
                        }
                        contentItem: Column {
                            spacing: Tokens.space12
                            Line {
                                visible: edit.choice && edit.modelData.marked
                                variant: "navStrong"
                                text: "Which edit did you mean?"
                            }
                            Repeater {
                                model: edit.modelData.proposals.filter(
                                    each => edit.open || each.id === edit.modelData.proposalId)
                                Preview {
                                    required property var modelData
                                    proposal: modelData
                                    bottomPadding: edit.choice ? Tokens.space12 : 0
                                }
                            }
                        }
                        onClicked: changes.editChosen(edit.modelData.id)
                    }
                    Button {
                        visible: edit.open && !edit.modelData.marked
                        variant: "ghost"
                        text: "Reject"
                        onClicked: if (!changes.drawing) changes.inkStore.dismiss(edit.modelData.id)
                    }
                    Line {
                        visible: !edit.open
                        height: Tokens.target
                        verticalAlignment: Text.AlignVCenter
                        color: Tokens.ink2
                        text: "Applying…"
                    }
                }
            }
        }
        Section {
            text: "Convert again"
            count: closed.count
            visible: closed.count > 0
            Repeater {
                id: closed
                model: JSON.parse(changes.again)
                Entry {
                    id: ended
                    required property var modelData
                    Repeater {
                        model: ended.modelData.proposals
                        Preview {
                            required property var modelData
                            proposal: modelData
                        }
                    }
                    Line {
                        color: Tokens.ink2
                        text: ended.modelData.reason
                    }
                    Button {
                        visible: ended.modelData.retryable
                        text: "Convert again"
                        onClicked: if (!changes.drawing) changes.retry(ended.modelData.members)
                    }
                }
            }
        }
        Section {
            text: "Converting"
            count: changes.converting
            visible: changes.converting > 0
        }
        Section {
            text: "Not converted"
            count: changes.unsent
            visible: changes.unsent > 0
            Line {
                color: Tokens.ink2
                text: "Tap Convert to send this ink."
            }
        }
    }
    Line {
        x: changes.inset
        y: Tokens.space16
        visible: column.height === 0
        variant: "body"
        color: Tokens.ink3
        text: "No changes on this page."
    }
    MouseArea {
        anchors.fill: column
        enabled: changes.settling
    }
    Timer {
        id: settle
        interval: 500
    }
}

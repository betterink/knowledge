pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Strokes

// Edits to decide on, then ink still waiting.
Flickable {
    id: changes
    required property InkStore inkStore
    // Edits waiting for a decision.
    required property int undecided
    required property real inset
    // In note order; IDs settle edits on one line.
    readonly property var edits: [...(changes.inkStore?.edits ?? [])].sort(
        (a, b) => changes.startLine(a) - changes.startLine(b) || (a.id < b.id ? -1 : 1))
    readonly property var groups: changes.inkStore?.groups ?? []
    // Strings compare by value, so unrelated ink holds up no tap.
    readonly property string review: JSON.stringify(
        changes.edits.filter(edit => edit.state === "open" || edit.state === "applying"))
    readonly property int converting: changes.groups.filter(group => group.phase === "queued").length
    readonly property int unsent: changes.groups.filter(group => group.phase === "drafting" && !group.refusal).length
    readonly property real rowWidth: changes.width - 2 * changes.inset

    function startLine(edit: var): int {
        return edit.proposals[0].hunks[0]?.startLine ?? 0
    }

    contentHeight: column.height + 2 * Tokens.space16
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    pixelAligned: true
    onInkStoreChanged: changes.contentY = 0
    onReviewChanged: settle.restart()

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
                    color: Tokens.ink3
                    font.strikeout: true
                }
                Source {
                    lines: hunk.modelData.after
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
                    Line {
                        visible: edit.choice
                        variant: "navStrong"
                        text: "Which edit did you mean?"
                    }
                    Repeater {
                        model: edit.modelData.proposals.filter(
                            each => edit.open || each.id === edit.modelData.proposalId)
                        Preview {
                            id: shown
                            required property var modelData
                            proposal: shown.modelData
                            bottomPadding: edit.choice ? Tokens.space12 : 0
                            Row {
                                visible: edit.open
                                spacing: Tokens.space8
                                Button {
                                    text: "Accept"
                                    onClicked: changes.inkStore.apply(edit.modelData.id, shown.modelData.id)
                                }
                                Button {
                                    visible: !edit.choice
                                    variant: "ghost"
                                    text: "Reject"
                                    onClicked: changes.inkStore.dismiss(edit.modelData.id)
                                }
                            }
                        }
                    }
                    Button {
                        visible: edit.choice
                        text: "None of these"
                        onClicked: changes.inkStore.dismiss(edit.modelData.id)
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
    // A list that just moved ignores taps, so a double tap decides once.
    MouseArea {
        anchors.fill: column
        enabled: settle.running
    }
    Timer {
        id: settle
        interval: 500
    }
}

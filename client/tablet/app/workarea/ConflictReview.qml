pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design
import Ink.Query

// One conflict's three excerpts and the decision between them.
Flickable {
    id: review
    required property QueryClient client
    required property ConflictStore store
    required property string conflictId
    property real inset
    // The comparison shown, which a decision reviews.
    property var conflict: null
    property string notice
    property bool editing: false
    readonly property bool sending: review.store.sending.includes(review.conflictId)
    signal closeRequested()

    function show(next: var) {
        if (review.conflict && next.hash !== review.conflict.hash)
            review.notice = "The note changed. Compare again."
        review.conflict = next
    }
    function decide(choice: int, replacement: string) {
        review.notice = ""
        review.store.resolve(review.conflict, choice, replacement)
    }

    contentHeight: column.height + 2 * Tokens.space16
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    pixelAligned: true

    Query {
        id: query
        client: review.client
        key: ["conflict", review.conflictId]
        onDataChanged: if (query.data) review.show(query.data)
    }
    Connections {
        target: review.store
        function onChanged(id: string, conflict: var) {
            if (id === review.conflictId) review.show(conflict)
        }
        function onFailed(id: string) {
            if (id === review.conflictId) review.notice = "Couldn't send this decision. Try again."
        }
        function onResolved(id: string) {
            if (id === review.conflictId) review.closeRequested()
        }
    }

    component Excerpt: Column {
        id: excerpt
        required property string label
        required property string source
        width: column.width
        spacing: Tokens.space8
        InkText {
            variant: "label"
            color: Tokens.ink2
            text: excerpt.label
        }
        InkText {
            width: excerpt.width
            variant: "nav"
            wrapMode: Text.Wrap
            color: excerpt.source ? Tokens.ink : Tokens.ink3
            text: excerpt.source || "No text"
        }
        Rule {
            width: excerpt.width
        }
    }
    component Decision: Button {
        width: column.width
    }

    Column {
        id: column
        x: review.inset
        y: Tokens.space16
        width: review.width - 2 * review.inset
        spacing: Tokens.space16
        InkText {
            width: column.width
            visible: text !== ""
            variant: "nav"
            color: Tokens.ink2
            wrapMode: Text.Wrap
            text: review.sending ? "Sending your decision…"
                : review.conflict ? review.notice
                : query.status === Query.Status.Error ? "Couldn't load this conflict." : "Loading…"
        }
        Column {
            width: column.width
            visible: review.conflict !== null
            spacing: Tokens.space16
            Excerpt {
                label: "Before both edits"
                source: review.conflict?.base ?? ""
            }
            Excerpt {
                label: "In the note now"
                source: review.conflict?.current ?? ""
            }
            Excerpt {
                label: "Not in the note"
                source: review.conflict?.proposed ?? ""
            }
        }
        T.TextArea {
            id: editor
            objectName: "conflictEditor"
            width: column.width
            visible: review.editing
            enabled: !review.sending
            implicitHeight: contentHeight + topPadding + bottomPadding
            padding: Tokens.space12
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: Tokens.ink
            selectionColor: Tokens.wash
            selectedTextColor: Tokens.ink
            font: Tokens.font("nav")
            background: Rectangle {
                color: Tokens.paper
                border.width: Tokens.hairline
                border.color: Tokens.ink
            }
        }
        Column {
            width: column.width
            visible: review.conflict !== null && !review.sending
            spacing: Tokens.space8
            Decision {
                visible: review.editing
                variant: "primary"
                text: "Save edited text"
                onClicked: review.decide(ConflictStore.Choice.Edit, editor.text)
            }
            Decision {
                visible: review.editing
                text: "Cancel edit"
                onClicked: review.editing = false
            }
            Decision {
                visible: !review.editing
                text: "Keep current"
                onClicked: review.decide(ConflictStore.Choice.KeepCurrent, "")
            }
            Decision {
                visible: !review.editing
                text: "Use other text"
                onClicked: review.decide(ConflictStore.Choice.ApplyMine, "")
            }
            Decision {
                visible: !review.editing
                text: "Edit text"
                onClicked: {
                    editor.text = review.conflict.proposed
                    review.editing = true
                    editor.forceActiveFocus()
                }
            }
            Decision {
                visible: !review.editing
                variant: "ghost"
                text: "Postpone"
                onClicked: review.closeRequested()
            }
        }
    }
}

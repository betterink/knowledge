pragma ComponentBehavior: Bound
import QtQuick
import Ink.Design
import Ink.Strokes

// Ink still waiting for its edits.
Flickable {
    id: changes
    required property InkStore inkStore
    required property real inset
    readonly property var groups: changes.inkStore?.groups ?? []
    readonly property int converting: changes.groups.filter(group => group.phase === "queued").length
    readonly property int unsent: changes.groups.filter(group => group.phase === "drafting" && !group.refusal).length
    readonly property real rowWidth: changes.width - 2 * changes.inset

    contentHeight: column.height + 2 * Tokens.space16
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    pixelAligned: true
    onInkStoreChanged: changes.contentY = 0

    component Line: InkText {
        width: changes.rowWidth
        variant: "nav"
        wrapMode: Text.Wrap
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

    Column {
        id: column
        x: changes.inset
        y: Tokens.space16
        spacing: Tokens.space32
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
}

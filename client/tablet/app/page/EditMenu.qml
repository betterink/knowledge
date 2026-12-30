pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// What one edit changes, with Accept and Reject, its readings, or Undo once accepted.
Rectangle {
    id: menu
    // Its id and proposals, as InkStore lists them; null with none.
    required property var edit
    // The source text under each of the first proposal's replacements.
    required property var removed
    // The proposal accepted for it; empty while it is undecided.
    required property string held
    // Its place among the page's undecided edits, from 1.
    required property int position
    required property int count
    readonly property var proposals: (menu.edit?.proposals ?? []).filter(each => !menu.held || each.id === menu.held)
    readonly property var replacements: menu.proposals[0]?.replacements ?? []
    readonly property bool choice: menu.proposals.length > 1
    readonly property string kind: menu.choice ? menu.proposals.length + " READINGS"
        : menu.removed.every(text => text === "") ? "INSERT"
        : menu.replacements.every(range => range.text === "") ? "DELETE" : "REPLACE"
    readonly property real wrap: Tokens.dp(320)
    // The page moved on just now, so a double tap decides once.
    readonly property alias settling: settle.running
    signal accepted(string proposalId)
    signal rejected()
    signal undone()
    onAccepted: settle.restart()
    onRejected: settle.restart()
    onUndone: settle.restart()

    function padded(value: int): string {
        return String(value).padStart(2, "0")
    }

    width: content.width + 2 * Tokens.space12
    height: content.height + Tokens.space12 + Tokens.space4
    color: Tokens.paper
    border.width: Tokens.hairline
    border.color: Tokens.ink

    // Text that is replaced or added; both sides of a change show.
    component Side: InkText {
        property bool alone: true
        visible: text !== ""
        width: Math.min(implicitWidth, menu.wrap)
        wrapMode: Text.Wrap
        maximumLineCount: alone ? 4 : 2
    }
    // Takes taps beside the buttons, and every tap while settling.
    MouseArea {
        anchors.fill: parent
        z: settle.running ? 1 : 0
    }
    Timer {
        id: settle
        interval: 500
    }
    Column {
        id: content
        x: Tokens.space12
        y: Tokens.space12
        spacing: Tokens.space8
        InkText {
            variant: "label"
            text: menu.held ? "ACCEPTED"
                : menu.padded(menu.position) + " / " + menu.padded(menu.count) + " · " + menu.kind
        }
        Repeater {
            model: menu.replacements
            Flow {
                id: change
                required property int index
                required property var modelData
                width: Math.min(before.implicitWidth + change.spacing + after.implicitWidth, menu.wrap)
                spacing: Tokens.space8
                Side {
                    id: before
                    alone: after.text === ""
                    color: Tokens.removed
                    font.strikeout: true
                    text: (menu.removed[change.index] ?? "").trim()
                }
                Side {
                    id: after
                    alone: before.text === ""
                    color: Tokens.added
                    font.underline: true
                    text: menu.choice ? "" : change.modelData.text.trim()
                }
            }
        }
        InkText {
            visible: menu.choice
            color: Tokens.ink2
            text: "Which edit did you mean?"
        }
        Column {
            visible: menu.choice
            Repeater {
                model: menu.choice ? menu.proposals : []
                T.AbstractButton {
                    id: reading
                    required property var modelData
                    width: menu.wrap
                    height: Tokens.target
                    text: reading.modelData.label
                    background: Rectangle {
                        color: reading.down ? Tokens.wash : Tokens.paper
                    }
                    contentItem: Column {
                        InkText {
                            width: reading.width
                            variant: "meta"
                            color: Tokens.ink3
                            text: reading.text
                        }
                        InkText {
                            width: reading.width
                            color: Tokens.added
                            font.underline: true
                            text: reading.modelData.replacements.map(range => range.text.trim()).join(" ")
                        }
                    }
                    onClicked: menu.accepted(reading.modelData.id)
                }
            }
        }
        Row {
            anchors.right: parent.right
            // The last icon lines up with the text's edge.
            anchors.rightMargin: (Tokens.iconSize - Tokens.target) / 2
            IconButton {
                visible: !menu.choice && !menu.held
                text: "Accept"
                contentItem: VectorPath {
                    path: "M20 6 L9 17 l-5 -5"
                }
                onClicked: menu.accepted(menu.proposals[0].id)
            }
            IconButton {
                visible: !menu.held
                text: "Reject"
                icon.name: "x"
                onClicked: menu.rejected()
            }
            IconButton {
                visible: menu.held !== ""
                text: "Undo"
                icon.name: "undo-2"
                onClicked: menu.undone()
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

// Popup list of actions; closes when one is triggered.
T.Popup {
    id: menu
    default property list<T.Action> actions
    implicitWidth: Tokens.dp(200)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    padding: Tokens.hairline
    focus: true
    background: Rectangle {
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.ink
    }
    contentItem: Column {
        Repeater {
            model: menu.actions
            T.AbstractButton {
                id: item
                required property T.Action modelData
                width: menu.availableWidth
                implicitHeight: Tokens.target
                leftPadding: Tokens.space16
                rightPadding: Tokens.space16
                action: modelData
                onClicked: menu.close()
                contentItem: InkText {
                    verticalAlignment: Text.AlignVCenter
                    text: item.text
                }
                background: Rectangle {
                    color: item.down ? Tokens.wash : "transparent"
                }
            }
        }
    }
}

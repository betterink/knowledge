pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQml.Models
import Ink.Design

// Pairs this device with a Core instance, one section per stage.
Item {
    id: screen
    required property PairingStore store
    required property AbstractItemModel instances
    signal rotateRequested()
    signal exitRequested()

    component Note: InkText {
        width: parent.width
        color: Tokens.ink2
        wrapMode: Text.Wrap
    }
    component Fingerprint: InkText {
        variant: "title"
        text: screen.store.fingerprint.match(/.{1,4}/g)?.join(" ") ?? ""
    }

    Item {
        id: bar
        width: screen.width
        height: Tokens.headerHeight
        IconButton {
            x: (Tokens.railWidth - width) / 2
            anchors.verticalCenter: bar.verticalCenter
            visible: screen.store.stage !== PairingStore.Stage.Choosing || screen.store.busy
            text: "Back"
            icon.name: "arrow-left"
            onClicked: screen.store.back()
        }
        InkText {
            anchors.centerIn: bar
            variant: "navStrong"
            text: "Pair this tablet"
        }
        IconButton {
            id: more
            anchors.right: bar.right
            anchors.rightMargin: Tokens.space8
            anchors.verticalCenter: bar.verticalCenter
            text: "More"
            icon.name: "more-horizontal"
            onClicked: menu.open()
            Menu {
                id: menu
                x: more.width - width
                y: more.height
                T.Action {
                    text: "Rotate"
                    onTriggered: screen.rotateRequested()
                }
                T.Action {
                    text: "Exit"
                    onTriggered: screen.exitRequested()
                }
            }
        }
        Rule {
            anchors.bottom: bar.bottom
            width: bar.width
        }
    }
    Column {
        id: heading
        anchors.top: bar.bottom
        anchors.topMargin: Tokens.space32
        anchors.horizontalCenter: screen.horizontalCenter
        width: Math.min(screen.width - 2 * Tokens.pagePad, Tokens.dp(820))
        spacing: Tokens.space12
        InkText {
            width: heading.width
            variant: "h1"
            text: ["Choose an instance", "Pair with " + screen.store.name, "Waiting for approval",
                "Compare the fingerprint", "Enter the code"][screen.store.stage]
        }
        Note {
            color: screen.store.busy ? Tokens.ink2 : Tokens.ink
            text: screen.store.busy ? "Waiting for " + screen.store.name + "…" : screen.store.error
        }
    }
    Loader {
        anchors.top: heading.bottom
        anchors.topMargin: Tokens.space12
        anchors.bottom: screen.bottom
        anchors.bottomMargin: Tokens.space32
        anchors.left: heading.left
        anchors.right: heading.right
        enabled: !screen.store.busy
        sourceComponent: [choosing, method, awaiting, confirming, entering][screen.store.stage]
    }

    Component {
        id: choosing
        Item {
            id: choices
            Note {
                visible: list.count === 0
                text: "Searching this network…"
            }
            ListView {
                id: list
                anchors.top: choices.top
                anchors.bottom: hint.top
                anchors.bottomMargin: Tokens.space16
                width: choices.width
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                boundsMovement: Flickable.StopAtBounds
                pixelAligned: true
                model: screen.instances
                delegate: T.AbstractButton {
                    id: row
                    required property int index
                    required property string name
                    required property string address
                    required property int port
                    width: list.width
                    implicitHeight: Tokens.dp(64)
                    padding: Tokens.space12
                    onClicked: screen.store.choose(screen.instances.index(row.index, 0))
                    contentItem: Column {
                        InkText {
                            width: row.availableWidth
                            variant: "bodyStrong"
                            text: row.name
                        }
                        InkText {
                            variant: "small"
                            color: Tokens.ink3
                            text: row.address + ":" + row.port
                        }
                    }
                    background: Rectangle {
                        color: row.down ? Tokens.wash : "transparent"
                        Rule {
                            anchors.bottom: parent.bottom
                            width: parent.width
                        }
                    }
                }
            }
            Note {
                id: hint
                anchors.bottom: manual.top
                anchors.bottomMargin: Tokens.space8
                text: "Not listed? Enter the server's address."
            }
            KeyPad {
                id: manual
                anchors.bottom: choices.bottom
                width: choices.width
                keys: "1234567890qwertyuiopasdfghjkl-zxcvbnm.:"
                placeholder: "Address"
                action: "Connect"
                onEntered: text => screen.store.chooseAddress(text)
            }
        }
    }
    Component {
        id: method
        Column {
            spacing: Tokens.space24
            Note {
                text: "The server at " + screen.store.address + " has this fingerprint."
            }
            Fingerprint {}
            Column {
                width: parent.width
                spacing: Tokens.space8
                Note {
                    text: "Approving this tablet in the workspace shows a code."
                }
                Button {
                    variant: "primary"
                    text: "Request approval"
                    onClicked: screen.store.requestApproval()
                }
            }
            Column {
                width: parent.width
                spacing: Tokens.space8
                Note {
                    text: "Running pair on the server prints a code."
                }
                Button {
                    text: "I have a code"
                    onClicked: screen.store.proceed()
                }
            }
        }
    }
    Component {
        id: awaiting
        Column {
            spacing: Tokens.space16
            Note {
                text: screen.store.expired
                    ? "The request expired. A code that was already issued can still be entered."
                    : "Approve this tablet in the workspace. Continue once it shows a code."
            }
            Button {
                variant: "primary"
                text: "Continue"
                onClicked: screen.store.proceed()
            }
            Button {
                visible: screen.store.expired
                text: "Request again"
                onClicked: screen.store.requestApproval()
            }
        }
    }
    Component {
        id: confirming
        Column {
            spacing: Tokens.space16
            Note {
                text: "The fingerprint next to the code must be the same as this one. If it differs, another"
                    + " server is answering and would receive the code."
            }
            Fingerprint {}
            Row {
                spacing: Tokens.space8
                Button {
                    variant: "primary"
                    text: "They match"
                    onClicked: screen.store.confirm()
                }
                Button {
                    text: "They differ"
                    onClicked: screen.store.reject()
                }
            }
        }
    }
    Component {
        id: entering
        KeyPad {
            keys: "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
            placeholder: "XXXX-XXXX"
            action: "Pair"
            minimum: 8
            limit: 8
            shown: typed.replace(/^(.{4})(.+)/, "$1-$2")
            onEntered: text => screen.store.redeem(text)
        }
    }
}

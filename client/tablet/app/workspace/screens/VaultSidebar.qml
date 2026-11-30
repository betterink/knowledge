pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Sidebar: the vault row, the vault tree and the sync footer.
Item {
    id: sidebar
    required property WorkspaceStore store
    required property string vaultName
    required property string selectedPath
    required property var expanded
    required property real barHeight
    readonly property real footerTop: footer.y
    // Footer status per sync state, given the sync time.
    readonly property var statusText: ({
        [WorkspaceStore.SyncState.NotSynced]: time => "NOT SYNCED",
        [WorkspaceStore.SyncState.Cached]: time => "CACHED " + time,
        [WorkspaceStore.SyncState.Syncing]: time => "SYNCING",
        [WorkspaceStore.SyncState.Synced]: time => "SYNCED " + time,
        [WorkspaceStore.SyncState.Offline]: time => "OFFLINE · CACHED " + time
    })
    signal folderOpened(string path)
    signal fileOpened(var node)
    signal toggled(string path)
    signal rotateRequested()
    signal aboutRequested()
    signal exitRequested()
    // The time when it is today, otherwise the date.
    function stamp(time: date): string {
        if (time.toDateString() === new Date().toDateString()) return Qt.formatTime(time, "HH:mm")
        return Qt.formatDate(time, "MMM dd").toUpperCase()
    }
    T.AbstractButton {
        id: vaultRow
        width: sidebar.width
        height: sidebar.barHeight
        leftPadding: Tokens.space16
        rightPadding: Tokens.space16
        text: sidebar.vaultName
        onClicked: sidebar.folderOpened("")
        contentItem: Item {
            Rectangle {
                id: brand
                width: Math.round(Tokens.dp(12))
                height: width
                anchors.verticalCenter: parent.verticalCenter
                color: sidebar.selectedPath === "" ? Tokens.accent : Tokens.ink
            }
            InkText {
                anchors.left: brand.right
                anchors.leftMargin: Tokens.space12
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                variant: "bodyStrong"
                text: vaultRow.text
            }
        }
        background: Rectangle {
            color: vaultRow.down ? Tokens.wash : "transparent"
        }
    }
    FolderTree {
        id: tree
        anchors.top: sidebar.top
        anchors.topMargin: sidebar.barHeight + Tokens.hairline + Tokens.space8
        anchors.bottom: footer.top
        width: sidebar.width
        root: sidebar.store.root
        selectedPath: sidebar.selectedPath
        expanded: sidebar.expanded
        onFolderOpened: path => sidebar.folderOpened(path)
        onFileOpened: node => sidebar.fileOpened(node)
        onToggled: path => sidebar.toggled(path)
    }
    OverflowCue {
        anchors.bottom: tree.bottom
        width: tree.width
        flickable: tree
        count: tree.count
        rowHeight: tree.rowHeight
        inset: tree.inset + tree.indent + Tokens.space4
    }
    Column {
        id: footer
        anchors.bottom: sidebar.bottom
        width: sidebar.width
        bottomPadding: Tokens.space8
        Rule {
            width: footer.width
        }
        Menu {
            id: menu
            x: Tokens.space8
            y: -height - Tokens.space8
            T.Action {
                text: "About"
                onTriggered: sidebar.aboutRequested()
            }
            T.Action {
                text: "Exit"
                onTriggered: sidebar.exitRequested()
            }
        }
        Row {
            x: Tokens.space16
            height: Tokens.dp(36)
            spacing: Tokens.space8
            LocationMark {
                readonly property bool offline: sidebar.store.syncState === WorkspaceStore.SyncState.Offline
                anchors.verticalCenter: parent.verticalCenter
                // Holds its slot in states it does not mark.
                opacity: offline || sidebar.store.syncState === WorkspaceStore.SyncState.Synced ? 1 : 0
                hollow: offline
            }
            InkText {
                anchors.verticalCenter: parent.verticalCenter
                variant: "meta"
                color: Tokens.ink2
                text: sidebar.statusText[sidebar.store.syncState](sidebar.stamp(sidebar.store.syncedAt))
            }
        }
        Row {
            x: Tokens.space8
            IconButton {
                text: "Refresh"
                icon.name: "refresh-cw"
                onClicked: sidebar.store.refresh()
            }
            IconButton {
                text: "Rotate"
                icon.name: "rotate-cw-square"
                onClicked: sidebar.rotateRequested()
            }
            IconButton {
                text: "More"
                icon.name: "more-horizontal"
                onClicked: menu.open()
            }
        }
    }
}

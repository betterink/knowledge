import QtQuick
import QtQuick.Templates as T
import Ink.Design

// Asks what to do with the unsaved scene of each drawing gone from the vault.
Toast {
    id: notice
    required property DrawingStore saves
    readonly property string fileId: notice.saves.deleted[0]?.id ?? ""
    readonly property string path: notice.saves.deleted[0]?.path ?? ""
    readonly property string error: notice.saves.deleted[0]?.error ?? ""
    readonly property string name: notice.path.slice(notice.path.lastIndexOf("/") + 1)
        .replace(/\.excalidraw(\.md)?$/, "")
    readonly property string message: notice.path === "" ? ""
        : notice.error ? `Couldn't restore “${notice.name}”: ${notice.error}`
                       : `“${notice.name}” was deleted, but has unsaved edits.`
    function update() {
        if (notice.message === "") notice.close()
        else if (!question.visible) notice.show(notice.message, review)
    }
    // Stays until the writer decides.
    duration: 0x7fffffff
    onMessageChanged: Qt.callLater(notice.update)
    Component.onCompleted: notice.update()
    // The answer is about the drawing asked about.
    onFileIdChanged: question.close()
    T.Action {
        id: review
        text: "Review"
        onTriggered: question.open()
    }
    Dialog {
        id: question
        title: `Restore “${notice.name}”?`
        message: `${notice.path} is no longer in the vault. Restoring it creates a new file with the drawing as this `
            + "tablet has it. Image links and other text of the old file are not restored."
        acceptText: "Restore"
        rejectText: "Discard edits"
        onAccepted: notice.saves.restore(notice.fileId)
        onRejected: notice.saves.drop(notice.fileId)
        onClosed: Qt.callLater(notice.update)
    }
}

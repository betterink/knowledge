import QtQuick
import Ink.Design

// A media image at its final size, with still tiles while loading or failed.
Item {
    id: frame
    // image://<provider>/<id>; empty means unsupported.
    property url source
    // Expected pixel size; sets the aspect before the image arrives.
    required property int mediaWidth
    required property int mediaHeight
    property string label
    // Names the format when unsupported, e.g. "MP4".
    property string type
    // loading, ready, error, offline or unsupported.
    readonly property string status: {
        if (frame.source.toString() === "") return "unsupported"
        if (image.status === Image.Ready) return "ready"
        if (image.status !== Image.Error) return "loading"
        return MediaStatus.failure(frame.source) === MediaFailure.Offline ? "offline" : "error"
    }
    readonly property var note: ({
        error: { icon: "refresh-cw", line: "Could not load · tap to retry" },
        offline: { icon: "refresh-cw", line: "Offline · tap to retry" },
        unsupported: { icon: "file", line: "Unsupported · " + frame.type }
    })[frame.status]

    // Requests source again; Qt does not cache failed loads.
    function retry() {
        image.source = ""
        image.source = Qt.binding(() => frame.source)
    }

    implicitWidth: frame.mediaWidth
    implicitHeight: frame.width * frame.mediaHeight / frame.mediaWidth
    Image {
        id: image
        anchors.fill: frame
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        sourceSize: Qt.size(frame.width, frame.height)
        source: frame.source
    }
    Rectangle {
        id: tile
        anchors.fill: frame
        visible: frame.status !== "ready"
        color: Tokens.paper
        border.width: Tokens.hairline
        border.color: Tokens.rule
        Column {
            id: notice
            visible: frame.note !== undefined
            anchors.centerIn: tile
            width: tile.width - 2 * Tokens.space24
            spacing: Tokens.space8
            Icon {
                anchors.horizontalCenter: notice.horizontalCenter
                name: frame.note?.icon ?? "file"
                color: Tokens.ink2
            }
            InkText {
                width: notice.width
                horizontalAlignment: Text.AlignHCenter
                color: Tokens.ink2
                text: frame.label
            }
            InkText {
                width: notice.width
                horizontalAlignment: Text.AlignHCenter
                variant: "label"
                color: Tokens.ink3
                text: frame.note?.line ?? ""
            }
        }
        TapHandler {
            enabled: frame.status === "error" || frame.status === "offline"
            onTapped: frame.retry()
        }
    }
}

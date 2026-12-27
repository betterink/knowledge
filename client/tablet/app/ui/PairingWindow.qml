import QtQuick
import QtQuick.Window
import QtQml.Models
import Ink.Design
import "qrc:/toolkit" as Toolkit

// Shown before Main while no connection is saved.
Window {
    id: window
    required property PairingStore pairingStore
    required property AbstractItemModel instances
    required property bool fullscreen
    width: fullscreen ? Screen.width : 900
    height: fullscreen ? Screen.height : 1200
    visible: true
    color: Tokens.paper
    title: "knowledge"
    Binding {
        target: Tokens
        property: "scale"
        value: Math.max(0.65, Math.min(surface.width, surface.height) / 900)
    }
    DeviceOrientation {
        onQuarterTurnsChanged: surface.quarterTurns = quarterTurns
    }
    Toolkit.RotatedSurface {
        id: surface
        PairingScreen {
            anchors.fill: parent
            store: window.pairingStore
            instances: window.instances
            onRotateRequested: surface.rotate()
            onExitRequested: exitDialog.open()
        }
    }
    Dialog {
        id: exitDialog
        title: "Exit knowledge?"
        message: "The tablet returns to its home screen."
        acceptText: "Exit"
        rejectText: "Cancel"
        onAccepted: Qt.quit()
    }
}

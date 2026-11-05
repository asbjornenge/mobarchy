import QtQuick
import org.kde.layershell as LayerShell
import Mobarchy.Shell

// The keyring asks the owner (ADR 0047): an app needs saved logins and they are locked, with
// the PIN; or a question to confirm. Over everything; not while the phone is locked (the
// prompt waits for the unlock, which unlocks the keyring too).
LayerWindow {
    id: sheet

    required property KeyringPrompter prompter
    required property Haptics haptics

    shown: prompter.active && !prompter.held
    onShownChanged: {
        pad.clear()
        if (shown)
            haptics.click()
    }
    color: "transparent"
    LayerShell.Window.scope: "mobarchy-keyring"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom
                               | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    Connections {
        target: sheet.prompter
        function onFailed() { pad.clear(); pad.shake() }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bgDark
        MouseArea { anchors.fill: parent }
    }

    Column {
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 28; topMargin: 56 }
        spacing: 14

        Text {
            width: parent.width
            text: "󰌾  " + (sheet.prompter.title || qsTr("Saved logins"))
            color: Theme.accent
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: 15; bold: true }
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: sheet.prompter.message
            color: Theme.fg
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: 17 }
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: sheet.prompter.description
            color: Theme.muted
            wrapMode: Text.Wrap
            font { family: Theme.font; pixelSize: 14 }
        }
    }

    PinPad {
        id: pad
        visible: !sheet.prompter.confirming
        anchors { horizontalCenter: parent.horizontalCenter; bottom: cancel.top; bottomMargin: 28 }
        title: qsTr("PIN")
        message: sheet.prompter.warning
        messageIsError: message.length > 0
        onEntered: (pin) => sheet.prompter.answer(pin)
    }

    Rectangle {
        visible: sheet.prompter.confirming
        anchors { horizontalCenter: parent.horizontalCenter; bottom: cancel.top; bottomMargin: 28 }
        width: Math.max(180, yes.implicitWidth + 48)
        height: 52
        radius: 26
        color: yesTap.pressed ? Theme.line : Theme.accent
        Text {
            id: yes
            anchors.centerIn: parent
            text: sheet.prompter.continueLabel || qsTr("Continue")
            color: Theme.bg
            font { family: Theme.font; pixelSize: 15; bold: true }
        }
        MouseArea { id: yesTap; anchors.fill: parent; onClicked: sheet.prompter.confirm() }
    }

    Text {
        id: cancel
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 48 }
        text: sheet.prompter.cancelLabel || qsTr("Cancel")
        color: Theme.muted
        font { family: Theme.font; pixelSize: 15 }
        MouseArea {
            anchors { fill: parent; margins: -16 }
            onClicked: sheet.prompter.cancel()
        }
    }
}

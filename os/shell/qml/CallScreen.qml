import QtQuick
import org.kde.layershell as LayerShell
import Mobarchy.Shell

// A call while the phone is locked (ADR 0031): who it is, and answer or decline, then mute,
// speaker and hang up, over the lock screen, as on other phones: a call is taken without
// unlocking. The Phone app has the rest (the keypad, a second call) once unlocked.
LayerWindow {
    id: screen

    required property Telephony telephony
    required property Contacts contacts
    required property Haptics haptics
    required property bool locked

    readonly property var call: {
        const calls = telephony.calls
        return calls.find(c => c.state === "incoming" || c.state === "waiting")
            ?? calls.find(c => c.state === "active" || c.state === "dialing" || c.state === "alerting")
            ?? null
    }
    readonly property bool ringing: call !== null && (call.state === "incoming" || call.state === "waiting")

    shown: locked && call !== null
    color: Theme.bgDark
    LayerShell.Window.scope: "mobarchy-call"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom
                               | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    // How long it has been up: from when this call became active.
    property string activePath: ""
    property date activeSince: new Date()
    property date now: new Date()
    onCallChanged: {
        if (call && call.state === "active" && call.path !== activePath) {
            activePath = call.path
            activeSince = new Date()
        }
    }
    Timer {
        interval: 1000
        running: screen.visible && !screen.ringing
        repeat: true
        triggeredOnStart: true
        onTriggered: screen.now = new Date()
    }
    function elapsed() {
        const s = Math.max(0, Math.floor((now - activeSince) / 1000))
        const m = Math.floor(s / 60)
        return m + ":" + String(s % 60).padStart(2, "0")
    }

    Column {
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: parent.height * 0.16 }
        width: parent.width - 48
        spacing: 12
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "󰏲"
            color: Theme.accent
            font { family: Theme.font; pixelSize: 56 }
            SequentialAnimation on scale {
                running: screen.visible && screen.ringing
                loops: Animation.Infinite
                NumberAnimation { to: 1.12; duration: 500; easing.type: Easing.OutQuad }
                NumberAnimation { to: 1.0; duration: 700; easing.type: Easing.InOutQuad }
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: screen.call ? (screen.contacts.nameFor(screen.call.number) || screen.call.number || qsTr("Unknown"))
                              : ""
            color: Theme.fg
            font { family: Theme.font; pixelSize: 32 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: screen.call !== null && screen.call.number !== ""
                     && screen.contacts.nameFor(screen.call.number) !== ""
            text: screen.call ? screen.call.number : ""
            color: Theme.muted
            font { family: Theme.font; pixelSize: 16 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: !screen.call ? ""
                  : screen.ringing ? qsTr("Incoming call")
                  : screen.call.state === "active" ? screen.elapsed()
                  : qsTr("Calling…")
            color: Theme.muted
            font { family: Theme.font; pixelSize: 18 }
        }
    }

    component RoundButton: Rectangle {
        id: button
        property string glyph
        property string label
        property color tint: Theme.panel
        property color ink: Theme.fg
        property bool on: false
        signal tapped()
        width: 76; height: 76; radius: 38
        color: tap.pressed ? Qt.darker(tint, 1.2) : (on ? Theme.accent : tint)
        border.color: Theme.line
        border.width: tint === Theme.panel ? 1 : 0
        Text {
            anchors.centerIn: parent
            text: button.glyph
            color: button.on ? Theme.bg : button.ink
            font { family: Theme.font; pixelSize: 30 }
        }
        Text {
            anchors { top: parent.bottom; topMargin: 8; horizontalCenter: parent.horizontalCenter }
            text: button.label
            color: Theme.muted
            font { family: Theme.font; pixelSize: 14 }
        }
        MouseArea {
            id: tap
            anchors.fill: parent
            onClicked: button.tapped()
        }
    }

    // Ringing: decline, answer.
    Row {
        visible: screen.ringing
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: parent.height * 0.14 }
        spacing: Math.min(140, screen.width * 0.3)
        RoundButton {
            glyph: "󰏵"; label: qsTr("Decline"); tint: Theme.red; ink: Theme.bg
            onTapped: { screen.haptics.click(); screen.telephony.hangup(screen.call.path) }
        }
        RoundButton {
            glyph: "󰏲"; label: qsTr("Answer"); tint: Theme.green; ink: Theme.bg
            onTapped: { screen.haptics.click(); screen.telephony.answer(screen.call.path) }
        }
    }

    // In the call: mute, speaker, Bluetooth (when a device is connected); hang up below.
    Column {
        visible: !screen.ringing
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: parent.height * 0.1 }
        spacing: 48
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: screen.telephony.bluetoothAvailable ? 36 : 56
            RoundButton {
                glyph: "󰍭"; label: qsTr("Mute"); on: screen.telephony.muted
                onTapped: { screen.haptics.click(); screen.telephony.setMuted(!screen.telephony.muted) }
            }
            RoundButton {
                glyph: "󰕾"; label: qsTr("Speaker"); on: screen.telephony.speaker
                onTapped: { screen.haptics.click(); screen.telephony.setSpeaker(!screen.telephony.speaker) }
            }
            RoundButton {
                visible: screen.telephony.bluetoothAvailable
                glyph: "󰂯"; label: qsTr("Bluetooth"); on: screen.telephony.bluetooth
                onTapped: { screen.haptics.click(); screen.telephony.setBluetooth(!screen.telephony.bluetooth) }
            }
        }
        RoundButton {
            anchors.horizontalCenter: parent.horizontalCenter
            glyph: "󰏵"; label: qsTr("End"); tint: Theme.red; ink: Theme.bg
            onTapped: { screen.haptics.click(); screen.telephony.hangup(screen.call.path) }
        }
    }
}

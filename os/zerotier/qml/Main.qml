import QtQuick
import QtQuick.Window

// One switch: ZeroTier on when it is needed. Its keepalives wake a sleeping phone, so off
// is the resting state, and stays off across a restart.
Window {
    id: win
    visible: true
    width: 420
    height: 760
    color: Theme.bg
    title: qsTr("ZeroTier")

    ZeroTier {
        id: zt
        watching: win.active
    }

    Column {
        anchors.centerIn: parent
        width: parent.width - 64
        spacing: 36

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "\u{F0582}"
            color: zt.on ? Theme.accent : Theme.muted
            font { family: Theme.font; pixelSize: 110 }
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: !zt.available ? qsTr("ZeroTier is not installed on this phone.")
                : zt.busy ? qsTr("…")
                : zt.error !== "" ? zt.error
                : zt.on ? (zt.network || qsTr("On"))
                : qsTr("Off")
            color: zt.error !== "" ? Theme.red : Theme.fg
            font { family: Theme.font; pixelSize: 26; bold: true }
        }

        // the switch
        Rectangle {
            id: sw
            anchors.horizontalCenter: parent.horizontalCenter
            width: 180
            height: 92
            radius: height / 2
            opacity: zt.available && !zt.busy ? 1 : 0.45
            color: zt.on ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.25) : Theme.panel
            border.color: zt.on ? Theme.accent : Theme.line
            border.width: 2
            Rectangle {
                width: 72
                height: 72
                radius: 36
                y: 10
                x: zt.on ? sw.width - width - 10 : 10
                color: zt.on ? Theme.accent : Theme.muted
                Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            }
            MouseArea {
                anchors.fill: parent
                enabled: zt.available && !zt.busy
                onClicked: zt.setOn(!zt.on)
            }
        }

        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: zt.on ? qsTr("Reachable from your other machines. The phone sleeps badly while this is on.")
                        : qsTr("Not reachable over ZeroTier. Stays off after a restart.")
            color: Theme.muted
            font { family: Theme.font; pixelSize: 17 }
        }
    }
}

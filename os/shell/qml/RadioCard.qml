pragma ComponentBehavior: Bound

import QtQuick
import Mobarchy.Shell

// A radio on the board (ADR 0059): a player with channels (MPRIS playlists, PlaylistPlayer),
// NRK's from os/radio. What is on, play and pause, and the channels to switch to: a tap on
// one plays it. Only when the player is installed (the store app); for the wide screen by
// default.
BoardCard {
    id: card

    // the player's bus name
    property string service: "org.mpris.MediaPlayer2.mobarchy_radio"
    readonly property PlaylistPlayer player: PlaylistPlayer { service: card.service }

    wanted: player.installed
    icon: "󰐹"
    title: player.identity || qsTr("Radio")

    readonly property string activeName: {
        const a = player.playlists.find(p => p.id === player.active)
        return a ? a.name : ""
    }

    Item {
        anchors.fill: parent

        Row {
            id: head
            anchors { left: parent.left; right: parent.right; top: parent.top }
            spacing: 14
            Rectangle {
                id: play
                width: 52; height: 52; radius: 26
                color: card.player.playing ? Theme.accent : Theme.bg
                Text {
                    anchors.centerIn: parent
                    text: card.player.playing ? "󰏤" : "󰐊"
                    color: card.player.playing ? Theme.bg : Theme.fg
                    font { family: Theme.font; pixelSize: 26 }
                }
                TapHandler { onTapped: card.player.playPause() }
            }
            Column {
                width: head.width - play.width - head.spacing
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: card.player.playing ? (card.player.title || card.activeName) : card.activeName
                    color: Theme.fg
                    font { family: Theme.font; pixelSize: 16; bold: true }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: card.player.playing ? card.player.artist : qsTr("Tap to listen")
                    color: Theme.muted
                    font { family: Theme.font; pixelSize: 13 }
                }
            }
        }

        // the channels
        Flow {
            anchors { left: parent.left; right: parent.right; top: head.bottom; topMargin: 14 }
            spacing: 8
            Repeater {
                model: card.player.playlists
                delegate: Rectangle {
                    id: chip
                    required property var modelData
                    readonly property bool current: modelData.id === card.player.active
                    width: label.implicitWidth + 24
                    height: 34
                    radius: 17
                    color: current ? Theme.accent : Theme.bg
                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: chip.modelData.name
                        color: chip.current ? Theme.bg : Theme.fg
                        font { family: Theme.font; pixelSize: 14 }
                    }
                    TapHandler {
                        onTapped: chip.current && card.player.playing ? card.player.playPause()
                                                                       : card.player.activate(chip.modelData.id)
                    }
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import org.kde.layershell as LayerShell
import Mobarchy.Shell

// Copy and paste, where the finger is (ADR 0056): hold a finger still in any app and this
// comes up beside it. What it offers is what can be done there: "Lim inn" where there is a
// text field and something copied (and the earlier copies), "Kopier" and "Klipp ut" when
// text is selected (most apps select the word held). The same bubble in every app: the
// shell knows of the hold from Hyprland (Mobarchy's plugin), of the field from the input
// method, of the selection from the primary selection, and the clipboard is its own.
// A selection made otherwise (handles dragged, a keyboard) brings it up where the finger
// last was held, or over the bottom of the screen.
LayerWindow {
    id: bubble

    required property Clipboard clipboard
    required property Keyboard keyboard
    required property Hyprland hyprland

    shown: false
    color: "transparent"
    width: Math.min(Screen.width - 16, row.implicitWidth + 12)
    height: 52 + (earlier ? Math.min(6, clipboard.history.length) * 44 + 8 : 0)
    LayerShell.Window.scope: "mobarchy-edit"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorLeft
    LayerShell.Window.exclusionZone: -1     // over everything, the keyboard included
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone
    LayerShell.Window.margins.left: Math.max(8, Math.min(Screen.width - width - 8, at.x - width / 2))
    // just above the line the finger is on (the finger is on the text: half a line and a
    // little); under it when there is no room above
    // (clear of the handles an app puts under what is selected)
    LayerShell.Window.margins.top: at.y - height - 26 >= 36 ? at.y - height - 26
                                   : Math.min(Screen.height - height - 8, at.y + 72)

    // where: the hold, or (none lately) over the bottom of the screen
    property point at: Qt.point(Screen.width / 2, Screen.height - 120)
    property real heldAt: 0
    // what is offered for copying (the selection, or the shell's own: offer())
    property string text: ""
    property bool copied: false
    property bool earlier: false        // the earlier copies, listed
    // (a selection that comes with typing is the app's own doing: a web page deletes a letter
    // by selecting it)
    property real lastKey: 0
    // when the selection last changed: a finger lifted just after has been moving its
    // handles, and the bubble is for what it has selected now
    property real selectedAt: 0

    readonly property bool canPaste: keyboard.active && clipboard.text !== ""
    readonly property bool canCopy: text.trim() !== ""
    readonly property bool canCut: canCopy && keyboard.active && text === clipboard.selected

    function up() {
        copied = false
        earlier = false
        if (!canPaste && !canCopy) {
            shown = false
            return
        }
        shown = true
        hide.restart()
    }
    // Offer text for copying (the shell's own selections, e.g. in the conversation).
    function offer(text) {
        if (text.trim() === "")
            return
        bubble.text = text
        if (Date.now() - heldAt > 30000)
            at = Qt.point(Screen.width / 2, Screen.height - 120)
        up()
    }

    Connections {
        target: bubble.hyprland
        function onHeld(monitor, x, y) {
            bubble.at = Qt.point(x, y)
            bubble.heldAt = Date.now()
            // (what was selected before this hold is not what is held now: the app says so
            // in a moment if it selects)
            bubble.text = ""
            bubble.up()
        }
        // A touch elsewhere on the app: looked away, or let go of what was selected. Unless
        // what was selected changed while it lasted (the finger was dragging the selection's
        // handles): then the bubble is back, for the whole selection. (It went at that lift,
        // and a long message selected had nothing to copy it with, 2026-11-19.)
        function onTouched() {
            if (bubble.copied)
                return
            const selected = bubble.clipboard.selected
            if (selected.trim() !== "" && Date.now() - bubble.selectedAt < 1500) {
                bubble.text = selected
                bubble.up()
                return
            }
            bubble.shown = false
        }
    }
    Connections {
        target: bubble.keyboard
        function onEdited() {
            bubble.lastKey = Date.now()
            bubble.shown = false
        }
        function onActiveChanged() { if (bubble.shown && !bubble.copied) bubble.up() }
    }
    Connections {
        target: bubble.clipboard
        function onSelectedChanged() {
            bubble.selectedAt = Date.now()
            const selected = bubble.clipboard.selected
            if (selected.trim() === "") {
                bubble.text = ""
                if (!bubble.copied)
                    bubble.up()
                return
            }
            if (Date.now() - bubble.lastKey < 600)
                return
            // (an app may say the same selection again: once is enough while it is up)
            if (bubble.shown && selected === bubble.text)
                return
            bubble.offer(selected)
        }
    }
    Timer {
        id: hide
        interval: bubble.copied ? 1000 : bubble.earlier ? 12000 : 6000
        onTriggered: bubble.shown = false
    }

    component Action: Rectangle {
        id: action
        property string label
        signal chosen()
        implicitWidth: actionLabel.implicitWidth + 28
        width: implicitWidth
        height: 40
        radius: 12
        color: actionTap.pressed ? Theme.line : "transparent"
        Text {
            id: actionLabel
            anchors.centerIn: parent
            text: action.label
            color: Theme.fg
            font { family: Theme.font; pixelSize: 15 }
        }
        TapHandler { id: actionTap; onTapped: action.chosen() }
    }

    Rectangle {
        anchors.fill: parent
        radius: 16
        color: Theme.panel
        border.color: bubble.copied ? Theme.green : Theme.accent

        Row {
            id: row
            x: 6
            y: 6
            spacing: 2
            Text {
                visible: bubble.copied
                height: 40
                leftPadding: 14
                rightPadding: 14
                verticalAlignment: Text.AlignVCenter
                text: "✓  " + qsTr("Kopiert")
                color: Theme.green
                font { family: Theme.font; pixelSize: 15 }
            }
            Action {
                visible: !bubble.copied && bubble.canCopy
                label: qsTr("Kopier")
                onChosen: {
                    bubble.clipboard.setText(bubble.text)
                    bubble.copied = true
                    hide.restart()
                }
            }
            Action {
                visible: !bubble.copied && bubble.canCut
                label: qsTr("Klipp ut")
                onChosen: {
                    bubble.clipboard.setText(bubble.text)
                    bubble.keyboard.backspace()     // (what is selected goes)
                    bubble.shown = false
                }
            }
            Action {
                visible: !bubble.copied && bubble.canPaste
                // (a password manager's secret is not shown, here either)
                label: qsTr("Lim inn")
                onChosen: {
                    bubble.keyboard.type(bubble.clipboard.text)
                    bubble.shown = false
                }
            }
            Action {
                visible: !bubble.copied && bubble.keyboard.active && bubble.clipboard.history.length > 1
                label: "\u{F014C}"
                onChosen: {
                    bubble.earlier = !bubble.earlier
                    hide.restart()
                }
            }
        }

        // the earlier copies: a tap types one
        Column {
            visible: bubble.earlier
            anchors { left: parent.left; right: parent.right; top: row.bottom; margins: 6 }
            Repeater {
                model: bubble.earlier ? bubble.clipboard.history.slice(0, 6) : []
                delegate: Rectangle {
                    id: entry
                    required property string modelData
                    width: parent.width
                    height: 44
                    radius: 10
                    color: entryTap.pressed ? Theme.line : "transparent"
                    Text {
                        anchors { fill: parent; leftMargin: 12; rightMargin: 12 }
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        text: entry.modelData.replace(/\s+/g, " ")
                        color: Theme.fg
                        font { family: Theme.font; pixelSize: 14 }
                    }
                    TapHandler {
                        id: entryTap
                        onTapped: {
                            bubble.keyboard.type(entry.modelData)
                            bubble.shown = false
                        }
                    }
                }
            }
        }
    }
}

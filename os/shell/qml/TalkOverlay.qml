pragma ComponentBehavior: Bound

import QtQuick
import org.kde.layershell as LayerShell
import Mobarchy.Shell

// Frigg (ADR 0026, 0037): the conversation with the agent, live or in text (FriggView), a
// layer of its own over whatever is on the screen. Opened by the home board's Frigg card, or
// by "Hei Frigg" (then live). It keeps clear of the status bar and the keyboard.
LayerWindow {
    id: overlay

    required property Agent agent
    required property Talk talk
    required property FriggSettings settings
    required property Keyboard keyboard
    property bool locked: false
    signal copyOffered(string text)
    signal loginOver()

    function openFrigg(how) { view.openWith(how) }
    function close() { if (view.open > 0) view.collapse() }

    // (not while Frigg uses the screen: she would see and tap her own overlay)
    readonly property bool wanted: (view.open > 0 || talk.talking) && !talk.usingScreen
    // Gone a moment after it is no longer wanted, the keyboard let go of first: Hyprland
    // crashed (refocusing) when a surface with the keyboard went.
    shown: false
    onWantedChanged: {
        if (wanted) {
            hideLater.stop()
            shown = true
        } else {
            hideLater.restart()
        }
    }
    Component.onCompleted: shown = wanted
    Timer { id: hideLater; interval: 120; onTriggered: overlay.shown = overlay.wanted }
    color: "transparent"
    LayerShell.Window.scope: "mobarchy-talk"
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom
                               | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: 0
    // The keyboard's focus while it is up (a hardware keyboard's keys, in text: FriggView.key),
    // from when it comes (a layer is given the focus as it is mapped) until it starts to go.
    // On demand, never exclusive: with an exclusive layer Hyprland gives every touch to that
    // layer, wherever it lands. In text the on-screen keyboard's keys and the line at the
    // bottom of the screen got none: nothing typed, and no way out (2026-11-12).
    LayerShell.Window.keyboardInteractivity: wanted && !view.closing && !locked
                                             ? LayerShell.Window.KeyboardInteractivityOnDemand
                                             : LayerShell.Window.KeyboardInteractivityNone
    onActiveChanged: if (active) view.takeKeys()

    // "Hei Frigg" (or Frigg started from elsewhere): open, live; ended by her (the owner said
    // they were done): closed again
    Connections {
        target: overlay.talk
        function onStateChanged() {
            if (overlay.talk.talking && view.open === 0)
                view.openWith("live")
        }
        function onFinished() {
            if (view.open > 0 && view.mode === "live")
                view.collapse()
        }
    }

    FriggView {
        id: view
        anchors.fill: parent
        agent: overlay.agent
        talk: overlay.talk
        settings: overlay.settings
        keyboard: overlay.keyboard
        locked: overlay.locked
        onCopyOffered: (text) => overlay.copyOffered(text)
        onLoginOver: overlay.loginOver()
    }
}

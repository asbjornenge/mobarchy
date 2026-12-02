import QtQuick
import QtWebEngine
import QtWebChannel
import Mobarchy.Shell

// Frigg live (ADR 0026): while Talk says a live conversation is on, ElevenLabs' agent runs in
// a page here (data/frigg-live), out of sight; it tells Talk what goes on, and Talk shows it.
// A page per conversation: its end unloads it, which ends the session.
Item {
    id: live

    required property Talk talk

    width: 1
    height: 1
    visible: false

    Loader {
        active: live.talk.liveOn
        sourceComponent: WebEngineView {
            width: 1
            height: 1
            url: "qrc:/qt/qml/Mobarchy/Shell/data/frigg-live/index.html"
            webChannel: WebChannel { registeredObjects: [live.talk] }
            // the microphone, for this page alone
            onPermissionRequested: (permission) => {
                if (permission.permissionType === WebEnginePermission.PermissionType.MediaAudioCapture)
                    permission.grant()
                else
                    permission.deny()
            }
            onRenderProcessTerminated: live.talk.liveError(qsTr("Frigg's page stopped"))
            Component.onCompleted: lifecycleState = WebEngineView.LifecycleState.Active
        }
    }
}

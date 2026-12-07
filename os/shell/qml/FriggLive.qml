import QtQuick
import QtWebEngine
import QtWebChannel
import Mobarchy.Shell

// Frigg live (ADR 0026): ElevenLabs' agent runs in a page here (data/frigg-live), out of sight;
// it tells Talk what goes on, and Talk shows it. The page is loaded ahead (where the agent is
// set up), so a conversation starts at once; it starts and ends one as Talk.liveOn says.
Item {
    id: live

    required property Talk talk

    width: 1
    height: 1
    visible: false

    Loader {
        active: live.talk.liveReady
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
            onRenderProcessTerminated: live.talk.liveError(qsTr("%1's page stopped").arg(Assistant.name))
            Component.onCompleted: lifecycleState = WebEngineView.LifecycleState.Active
        }
    }
}

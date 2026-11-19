pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Window
import QtWebEngine
import Mobarchy.Browser

// A web app on the home screen (mobarchy-browser --app=URL --app-id=ID): the site alone, as
// a phone app, without the browser's bar; its own profile (its logins are its own); the
// phone's user agent, so sites send their mobile versions. Pages it opens in new windows
// (sign-ins, pop-ups) come over it with a close button; a swipe in from the left goes back.
Window {
    id: win
    width: 450; height: 900
    visible: true
    color: Theme.bg
    title: view.title || appId

    function mobileAgent(ua) {
        return ua.replace(/\([^)]*Linux[^)]*\)/, "(Linux; Android 15; Mobarchy)")
                 .replace(/ QtWebEngine\/[\d.]+/, "")
                 .replace(/ Safari\//, " Mobile Safari/")
    }

    // the notifications shown now: the phone's id -> the page's notification
    property var notes: ({})
    FilePortal {
        id: filePortal
        property var asking: null       // the page's request, while the chooser is up
        onChosen: (paths) => { if (asking) asking.dialogAccept(paths); asking = null }
        onCancelled: { if (asking) asking.dialogReject(); asking = null }
    }
    WebNotifier {
        id: notifier
        onActivated: (id) => {
            const n = win.notes[id]
            if (!n)
                return
            n.click()
            win.requestActivate()
        }
        onClosed: (id) => {
            const n = win.notes[id]
            if (n) {
                n.close()
                delete win.notes[id]
            }
        }
    }
    WebEngineProfile {
        id: profile
        storageName: "app-" + appId
        offTheRecord: false
        persistentCookiesPolicy: WebEngineProfile.AllowPersistentCookies
        httpCacheType: WebEngineProfile.DiskHttpCache
        // Web Push: the app's server reaches it through the browser engine's push service (a
        // connection this process keeps), its service worker shows a notification, and that
        // is the phone's own (ADR 0052).
        isPushServiceEnabled: true
        onPresentNotification: (notification) => {
            const id = notifier.post(notification.title, notification.message, appId)
            if (!id)
                return
            win.notes[id] = notification
            notification.show()
        }
        onDownloadRequested: (download) => {
            download.downloadDirectory = StandardPaths.writableLocation(StandardPaths.DownloadLocation)
                .toString().replace("file://", "")
            download.accept()
        }
        Component.onCompleted: {
            httpUserAgent = win.mobileAgent(httpUserAgent)
            addWordTap()
        }
        // a word tapped twice is selected (scripts/wordtap.js), in every page and frame
        function addWordTap() {
            const s = WebEngine.script()
            s.name = "mobarchy-wordtap"
            s.sourceUrl = Qt.resolvedUrl("../scripts/wordtap.js")
            s.injectionPoint = WebEngineScript.DocumentReady
            s.worldId = WebEngineScript.ApplicationWorld
            s.runsOnSubFrames = true
            userScripts.insert(s)
        }
    }

    // Back in front after a while behind another app: the page shown again (as in the
    // browser, Main.qml: else it can come back black until touched).
    property bool reshowing: false
    property real inactiveSince: 0
    onActiveChanged: {
        if (active && resting) {
            view.lifecycleState = WebEngineView.LifecycleState.Active
            resting = false
        }
        if (!active) {
            inactiveSince = Date.now()
        } else if (inactiveSince > 0 && Date.now() - inactiveSince > 2000) {
            reshowing = true
            Qt.callLater(() => win.reshowing = false)
        }
    }

    // Out of sight for a while (and silent): the page rests. Its scripts stop and it draws
    // nothing, so it costs nothing, while this process still hears the push service: a push
    // wakes the page's service worker, which shows its notification (ADR 0052). Back in
    // front, the page goes on where it was.
    property bool resting: false
    Timer {
        interval: 10000
        running: !win.active && !win.resting
        repeat: true
        onTriggered: {
            if (view.recentlyAudible || view.loading)
                return
            win.resting = true
            view.lifecycleState = WebEngineView.LifecycleState.Frozen
        }
    }
    WebEngineView {
        id: view
        // A page asking for files gets the phone's own chooser (ADR 0057), through the portal: the
        // pictures or the folders, several at once where the page takes several. Saving, and a
        // portal that can't be asked, are left to Qt's dialog.
        onFileDialogRequested: (request) => {
            if (request.mode === FileDialogRequest.FileModeSave)
                return
            if (!filePortal.open("", request.mode === FileDialogRequest.FileModeOpenMultiple,
                                 request.mode === FileDialogRequest.FileModeUploadFolder, request.acceptedMimeTypes))
                return
            request.accepted = true
            filePortal.asking = request
        }
        // Text is the shell's to copy and paste, where the finger is held (ADR 0056): in a
        // field, and on text selected, the page's own menus stay away (the desktop's context
        // menu, and the bar over a touch selection). On a link or a picture the menu comes.
        onContextMenuRequested: (request) => {
            if (request.isContentEditable || (request.selectedText !== "" && request.linkUrl.toString() === ""
                                              && request.mediaType === ContextMenuRequest.MediaTypeNone))
                request.accepted = true
        }
        onTouchSelectionMenuRequested: (request) => request.accepted = true
        anchors.fill: parent
        visible: !win.reshowing && !win.resting
        profile: profile
        url: BrowserBus.startUrls()[0]
        settings.scrollAnimatorEnabled: true
        settings.fullScreenSupportEnabled: true
        settings.touchIconsEnabled: true
        onNewWindowRequested: (request) => popup.open(request)
        onFullScreenRequested: (request) => {
            request.accept()
            win.visibility = request.toggleOn ? Window.FullScreen : Window.AutomaticVisibility
        }
        // (notifications and the clipboard, as an installed app has them; the camera, the
        // microphone and the location: asked, as the browser asks)
        onPermissionRequested: (permission) => {
            if (permission.permissionType === WebEnginePermission.PermissionType.Notifications
                    || permission.permissionType === WebEnginePermission.PermissionType.ClipboardReadWrite)
                permission.grant()
            else
                permissionSheet.ask(view, permission)
        }
    }

    // A window the page opened (a sign-in with Google, a pop-up): over the app, until it
    // closes itself or is closed.
    Item {
        id: popup
        anchors.fill: parent
        visible: false
        function open(request) {
            visible = true
            request.openIn(popupView)
        }
        Rectangle { anchors.fill: parent; color: Theme.bg }
        WebEngineView {
            id: popupView
            // Text is the shell's to copy and paste, where the finger is held (ADR 0056): in a
            // field, and on text selected, the page's own menus stay away (the desktop's context
            // menu, and the bar over a touch selection). On a link or a picture the menu comes.
            onContextMenuRequested: (request) => {
                if (request.isContentEditable || (request.selectedText !== "" && request.linkUrl.toString() === ""
                                                  && request.mediaType === ContextMenuRequest.MediaTypeNone))
                    request.accepted = true
            }
            onTouchSelectionMenuRequested: (request) => request.accepted = true
            anchors { fill: parent; topMargin: 44 }
            visible: !win.reshowing
            profile: profile
            onWindowCloseRequested: popup.visible = false
            onNewWindowRequested: (request) => request.openIn(popupView)
        }
        Rectangle {
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: 44
            color: Theme.panel
            Text {
                anchors { left: parent.left; leftMargin: 16; right: closeButton.left; verticalCenter: parent.verticalCenter }
                text: popupView.title
                elide: Text.ElideRight
                color: Theme.fg
                font { family: Theme.font; pixelSize: 14 }
            }
            Text {
                id: closeButton
                anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                text: "󰅖"
                color: Theme.fg
                font { family: Theme.font; pixelSize: 20 }
                MouseArea {
                    anchors { fill: parent; margins: -12 }
                    onClicked: popup.visible = false
                }
            }
        }
    }

    // Back and forward: a swipe in from the left edge (a pop-up's page, or the pop-up
    // closed), and from the right
    EdgeSwipe {
        enabled_: popup.visible || view.canGoBack
        onGo: {
            if (popup.visible)
                popupView.canGoBack ? popupView.goBack() : (popup.visible = false)
            else
                view.goBack()
        }
    }
    EdgeSwipe {
        fromRight: true
        enabled_: popup.visible ? popupView.canGoForward : view.canGoForward
        onGo: popup.visible ? popupView.goForward() : view.goForward()
    }

    PermissionSheet {
        id: permissionSheet
        z: 10
    }

    Connections {
        target: BrowserBus
        function onShowRequested() {
            win.raise()
            win.requestActivate()
        }
    }
}

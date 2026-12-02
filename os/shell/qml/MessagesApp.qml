pragma ComponentBehavior: Bound

import QtQuick
import QtCore
import Mobarchy.Shell

// Messages (ADR 0031): SMS over ofono (Telephony), kept in messages.json (threads by
// number) so the agent reads and writes them too. A list of threads; a tap opens the
// conversation with a composer. Its own window (mobarchy-shell --messages). A new message
// (the "+") starts a thread: a number, or a contact picked from those matching what is typed.
Window {
    id: win
    Clipboard { id: clipboard }

    visible: true
    title: qsTr("Messages")
    color: Theme.bg

    Telephony {
        id: tel
        onMessagesChanged: win.reload()
    }

    Contacts { id: contacts }

    // pictures (or other files) picked to go with the message being written: an MMS
    property var attached: []
    FilePortal {
        id: picker
        onChosen: (paths) => {
            const all = win.attached.slice()
            for (const p of paths)
                if (all.indexOf(p) < 0)
                    all.push(p)
            win.attached = all
        }
    }
    // a conversation asked for (a notification tapped): at the start, or while open
    AppLink {
        name: "org.mobarchy.Messages"
        service: true
        onShowRequested: (number) => win.show(number)
    }
    // A message's text as the bubble shows it: what it says, with the addresses in it as
    // links: https://…, http://…, www.…, and a bare name as it is mostly written
    // ("example.no", "example.no/time": a name under a country's or one of the common
    // endings). What ends a sentence after one is not part of it, and a mail address is none.
    readonly property var linkPattern: new RegExp(
        "(?:https?:\\/\\/|www\\.)[^\\s<>\"]+"
        + "|(?:[a-z0-9](?:[a-z0-9-]*[a-z0-9])?\\.)+"
        + "(?:[a-z]{2}|com|net|org|info|app|dev|online|site|shop|store|tech|cloud|blog|page|link|live|news|email|team|work|world|today|xyz)"
        + "(?![a-z0-9-])(?:[\\/?#][^\\s<>\"]*)?", "gi")
    function linked(text) {
        const esc = (t) => t.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        const re = linkPattern
        re.lastIndex = 0
        let out = "", at = 0, m
        while ((m = re.exec(text)) !== null) {
            const before = m.index > 0 ? text[m.index - 1] : " "
            const scheme = /^(?:https?:\/\/|www\.)/i.test(m[0])
            // (part of a longer word or of a mail address: "a.b@example.no", "x_example.no";
            // a bare name whose ending has capitals is a sentence without its space: "Hei.No")
            if (/[A-Za-z0-9@_.\-\/]/.test(before) || text[m.index + m[0].length] === "@"
                    || (!scheme && /[A-Z]/.test(m[0].split(/[\/?#]/)[0].split(".").pop()))) {
                re.lastIndex = m.index + Math.max(1, m[0].indexOf(".") + 1)
                continue
            }
            let url = m[0].replace(/[.,;:!?)\]'"]+$/, "")
            out += esc(text.slice(at, m.index))
            const href = /^https?:\/\//i.test(url) ? url : "https://" + url
            // (the address as it is: what stands in href is handed back letter for letter,
            // an "&amp;" too, and a page was opened without its last parameter; an address
            // here has no quote or angle bracket in it)
            out += '<a href="' + href + '"><u>' + esc(url) + "</u></a>"
            at = m.index + url.length
            re.lastIndex = at
        }
        return (out + esc(text.slice(at))).replace(/\n/g, "<br>")
    }
    function show(number) {
        win.compose = ""
        win.open = number
        win.requestActivate()
    }
    property var threadData: ({})
    property var numbers: []
    property string open: ""          // the thread being read ("" = the list)
    property string compose: ""       // a new thread's number while typing it

    // the newest conversation first
    function lastTime(number) {
        const t = threadData[number]
        return t && t.length ? (t[t.length - 1].time ?? 0) : 0
    }
    function reload() {
        threadData = tel.threads()
        numbers = Object.keys(threadData).sort((a, b) => lastTime(b) - lastTime(a))
        if (open !== "")
            markRead(open)
    }
    // read: when the conversation was last open, per number (unread: a message in since)
    Settings {
        id: readState
        location: StandardPaths.writableLocation(StandardPaths.GenericStateLocation) + "/mobarchy/messages-read.ini"
        property string read: "{}"
    }
    property var readAt: JSON.parse(readState.read)
    function unread(number) {
        const t = threadData[number] ?? []
        const seen = readAt[number] ?? 0
        return t.some(m => m.incoming && (m.time ?? 0) > seen)
    }
    function markRead(number) {
        const r = Object.assign({}, readAt)
        r[number] = Math.floor(Date.now() / 1000)
        readAt = r
        readState.read = JSON.stringify(r)
    }
    onOpenChanged: if (open !== "") markRead(open)
    // mobarchy-shell --messages [number]
    Component.onCompleted: {
        reload()
        const args = Qt.application.arguments
        const i = args.indexOf("--messages")
        if (i >= 0 && i + 1 < args.length)
            Qt.callLater(() => win.show(args[i + 1]))
    }

    // --- thread list ---
    Item {
        anchors.fill: parent
        // (under a conversation being swiped away, too)
        visible: (win.open === "" && win.compose === "") || conversation.x > 0

        Text {
            id: title
            anchors { left: parent.left; leftMargin: 20; top: parent.top; topMargin: 22 }
            text: qsTr("Messages")
            color: Theme.fg
            font { family: Theme.font; pixelSize: 26; bold: true }
        }
        Rectangle {
            anchors { right: parent.right; rightMargin: 18; verticalCenter: title.verticalCenter }
            width: 40; height: 40; radius: 20
            color: newTap.pressed ? Theme.line : Theme.panel
            Text { anchors.centerIn: parent; text: "+"; color: Theme.fg; font.pixelSize: 26 }
            TapHandler { id: newTap; onTapped: win.compose = " " }   // a space marks "composing"
        }

        ListView {
            anchors { left: parent.left; right: parent.right; top: title.bottom; topMargin: 14; bottom: parent.bottom }
            clip: true
            boundsBehavior: Theme.boundsBehavior
            model: win.numbers
            delegate: Rectangle {
                id: row
                required property string modelData
                width: ListView.view.width
                height: 68
                color: rowTap.pressed ? Theme.panel : "transparent"
                readonly property var last: {
                    const t = win.threadData[modelData]
                    return t && t.length ? t[t.length - 1] : null
                }
                readonly property bool unread: win.unread(modelData)
                // unread: a dot, and the name and the last message bright
                Rectangle {
                    visible: row.unread
                    anchors { left: parent.left; leftMargin: 8; verticalCenter: parent.verticalCenter }
                    width: 8; height: 8; radius: 4
                    color: Theme.accent
                }
                Column {
                    anchors { left: parent.left; leftMargin: 24; right: when.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: contacts.nameFor(row.modelData) || row.modelData
                        color: Theme.fg
                        font { family: Theme.font; pixelSize: 16; bold: row.unread }
                    }
                    Text {
                        width: parent.width
                        // (one line: a long message's lines run into the next row otherwise)
                        text: (row.last && row.last.incoming ? "" : "→ ") + (!row.last ? "" : row.last.text !== "" ? row.last.text.replace(/\s+/g, " ")
                                 : (row.last.attachments ?? []).length ? "\u{F0100}  " + qsTr("Picture") : "")
                        maximumLineCount: 1
                        color: row.unread ? Theme.fg : Theme.muted
                        font { family: Theme.font; pixelSize: 13 }
                        elide: Text.ElideRight
                    }
                }
                Text {
                    id: when
                    anchors { right: parent.right; rightMargin: 20; top: parent.top; topMargin: 14 }
                    text: {
                        if (!row.last || !row.last.time)
                            return ""
                        const d = new Date(row.last.time * 1000)
                        return d.toDateString() === new Date().toDateString() ? Qt.formatTime(d, "HH:mm")
                             : d.toLocaleDateString(Qt.locale(), "d MMM")
                    }
                    color: row.unread ? Theme.accent : Theme.muted
                    font { family: Theme.font; pixelSize: 12 }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line; opacity: 0.4 }
                TapHandler { id: rowTap; onTapped: win.open = row.modelData }
            }
        }
    }

    // --- a conversation (or a new one) ---
    Item {
        id: conversation
        width: parent.width
        height: parent.height
        visible: win.open !== "" || win.compose !== ""
        // A swipe to the right goes back to the list: the conversation follows the finger and
        // shows the list under it; let go past a third (or flicked), it goes, else it comes back.
        property real away: 0       // where a swipe that went left it, on its way out
        x: back.active ? Math.max(0, back.translation.x) : away
        Behavior on x { enabled: !back.active && !gone.running; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        DragHandler {
            id: back
            target: null
            xAxis.enabled: true
            yAxis.enabled: false
            acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Mouse
            // (where it was and how fast, kept as it moves: at the release they are reset)
            property real lastX: 0
            property real speed: 0
            onTranslationChanged: if (active) { lastX = translation.x; speed = centroid.velocity.x }
            onActiveChanged: {
                if (active)
                    return
                if (lastX > conversation.width / 3 || (lastX > 40 && speed > 600)) {
                    conversation.away = lastX
                    gone.from = lastX
                    gone.start()
                }
                lastX = 0
            }
        }
        NumberAnimation {
            id: gone
            target: conversation; property: "away"; to: conversation.width; duration: 160
            easing.type: Easing.OutCubic
            onFinished: { win.open = ""; win.compose = ""; conversation.away = 0 }
        }
        Rectangle { anchors.fill: parent; color: Theme.bg; z: -1 }
        readonly property string number: win.open !== "" ? win.open : win.compose.trim()

        // header: back + number (or a field for a new number)
        Item {
            id: head
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: 56
            Text {
                anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
                text: "‹"; color: Theme.accent; font { family: Theme.font; pixelSize: 34 }
                TapHandler { onTapped: { win.open = ""; win.compose = "" } }
            }
            Text {
                visible: win.open !== ""
                anchors.centerIn: parent
                text: contacts.nameFor(win.open) || win.open
                color: Theme.fg; font { family: Theme.font; pixelSize: 17 }
            }
            TextInput {
                id: toField
                visible: win.compose !== ""
                anchors { left: parent.left; leftMargin: 60; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                text: ""
                onTextChanged: win.compose = " " + text
                color: Theme.fg; font { family: Theme.font; pixelSize: 17 }
                Text { visible: parent.text === ""; text: qsTr("Name or number"); color: Theme.muted; font: parent.font }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line; opacity: 0.4 }
        }

        // a new message: the contacts that match what is typed, to pick one
        ContactList {
            visible: win.compose !== ""
            anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: composer.top }
            z: 1
            book: contacts
            showSearch: false
            query: toField.text
            actions: ["message", "copy"]
            onMessage: (number) => win.show(number)
        }
        ListView {
            id: thread
            anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: composer.top; margins: 12 }
            clip: true
            spacing: 8
            boundsBehavior: Theme.boundsBehavior
            model: win.open !== "" ? (win.threadData[win.open] ?? []) : []
            delegate: Column {
                id: message
                required property var modelData
                width: thread.width
                spacing: 3
                // an outgoing SMS: whether it went (Telephony keeps the status in messages.json)
                readonly property string status: modelData.incoming ? "" : (modelData.status ?? "")
                // an MMS coming in (ADR 0055): on its way, here, or not fetched
                readonly property string fetching: modelData.incoming ? (modelData.status ?? "") : ""
                // what came with it: pictures shown, anything else named
                Repeater {
                    model: message.modelData.attachments ?? []
                    delegate: Item {
                        id: attachment
                        required property var modelData
                        readonly property bool picture: (modelData.type ?? "").startsWith("image/")
                        width: thread.width
                        height: picture ? shown.height : named.height
                        Image {
                            id: shown
                            visible: attachment.picture
                            anchors.left: message.modelData.incoming ? parent.left : undefined
                            anchors.right: message.modelData.incoming ? undefined : parent.right
                            source: attachment.picture ? "file://" + attachment.modelData.path : ""
                            asynchronous: true
                            autoTransform: true
                            fillMode: Image.PreserveAspectFit
                            // (decoded no bigger than shown: a camera's picture is many megapixels)
                            sourceSize.width: thread.width * 0.75 * Screen.devicePixelRatio
                            width: Math.min(thread.width * 0.75, implicitWidth > 0 ? implicitWidth / Screen.devicePixelRatio : thread.width * 0.75)
                            height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 160
                            TapHandler {
                                onTapped: Qt.openUrlExternally("file://" + attachment.modelData.path)
                                // held: kept among the owner's pictures (Pictures/Messages)
                                onLongPressed: {
                                    savedNote.ok = tel.savePicture(attachment.modelData.path) !== ""
                                    savedNote.restart()
                                }
                            }
                            Rectangle {
                                visible: savedNote.running
                                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 10 }
                                width: savedText.implicitWidth + 24; height: 30; radius: 15
                                color: Qt.alpha(Theme.bgDark, 0.85)
                                Text {
                                    id: savedText
                                    anchors.centerIn: parent
                                    text: savedNote.ok ? qsTr("Saved in Pictures") : qsTr("Could not be saved")
                                    color: savedNote.ok ? Theme.fg : Theme.red
                                    font { family: Theme.font; pixelSize: 13 }
                                }
                                Timer { id: savedNote; property bool ok: true; interval: 1800 }
                            }
                        }
                        Rectangle {
                            id: named
                            visible: !attachment.picture
                            anchors.left: message.modelData.incoming ? parent.left : undefined
                            anchors.right: message.modelData.incoming ? undefined : parent.right
                            width: Math.min(nameText.implicitWidth + 24, thread.width * 0.8)
                            height: nameText.implicitHeight + 18
                            radius: 16
                            color: Theme.panel
                            border.color: Theme.line
                            Text {
                                id: nameText
                                anchors { left: parent.left; right: parent.right; margins: 12; verticalCenter: parent.verticalCenter }
                                text: "\u{F0066}  " + (attachment.modelData.path ?? "").split("/").pop()
                                elide: Text.ElideMiddle
                                color: Theme.fg
                                font { family: Theme.font; pixelSize: 14 }
                            }
                            TapHandler { onTapped: Qt.openUrlExternally("file://" + attachment.modelData.path) }
                        }
                    }
                }
                Row {
                width: thread.width
                height: childrenRect.height
                visible: message.modelData.text !== ""
                layoutDirection: message.modelData.incoming ? Qt.LeftToRight : Qt.RightToLeft
                Rectangle {
                    width: Math.min(bubble.implicitWidth + 24, thread.width * 0.8)
                    height: bubble.implicitHeight + 18
                    radius: 16
                    color: message.modelData.incoming ? Theme.panel
                           : message.status === "failed" ? Theme.red : Theme.accent
                    opacity: message.status === "sending" ? 0.6 : 1
                    Text {
                        id: bubble
                        anchors { left: parent.left; right: parent.right; margins: 12; verticalCenter: parent.verticalCenter }
                        // (its addresses are links: a code's or a parcel's page is a tap away)
                        text: win.linked(message.modelData.text)
                        textFormat: Text.StyledText
                        linkColor: color
                        wrapMode: Text.Wrap
                        color: message.modelData.incoming ? Theme.fg : Theme.bg
                        font { family: Theme.font; pixelSize: 15 }
                    }
                    // held: the text to the clipboard (to send it again, or anywhere)
                    // tapped on an address: that page. (Asked of the text here, not left to the
                    // text itself: it took the touch on a link whole, and a hold there opened
                    // the page instead of copying.)
                    TapHandler {
                        onTapped: (point) => {
                            const at = bubble.mapFromItem(parent, point.position)
                            const link = bubble.linkAt(at.x, at.y)
                            if (link !== "")
                                Qt.openUrlExternally(link)
                        }
                        onLongPressed: {
                            clipboard.setText(message.modelData.text)
                            copiedNote.restart()
                        }
                    }
                }
                }
                Text {
                    anchors.right: message.modelData.incoming ? undefined : parent.right
                    anchors.left: message.modelData.incoming ? parent.left : undefined
                    anchors.margins: 6
                    visible: copiedNote.running
                    text: qsTr("Copied")
                    color: Theme.muted
                    font { family: Theme.font; pixelSize: 12 }
                    Timer { id: copiedNote; interval: 1500 }
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    visible: message.fetching === "receiving" || message.fetching === "failed"
                    text: message.fetching === "receiving" ? qsTr("A picture message is being fetched…")
                          : qsTr("A picture message could not be fetched")
                    color: message.fetching === "failed" ? Theme.red : Theme.muted
                    font { family: Theme.font; pixelSize: 12 }
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    width: thread.width - 12
                    horizontalAlignment: Text.AlignRight
                    wrapMode: Text.Wrap
                    visible: message.status === "sending" || message.status === "failed"
                    text: message.status === "sending" ? qsTr("Sending…")
                          : (message.modelData.attachments ?? []).length > 0
                            ? ((message.modelData.error ?? "") !== ""
                               ? qsTr("The picture message was not sent: %1").arg(message.modelData.error)
                               : qsTr("The picture message was not sent"))
                          : qsTr("Not sent: it goes again when there is a network")
                    color: message.status === "failed" ? Theme.red : Theme.muted
                    font { family: Theme.font; pixelSize: 12 }
                }
            }
            // At the newest, and kept there as pictures above it come in and take their
            // room (they are read after the thread is laid out: the newest slid out of sight,
            // and with it whether it was sent), until the owner goes up to read.
            property bool pinned: true
            onCountChanged: { pinned = true; positionViewAtEnd() }
            onModelChanged: { pinned = true; positionViewAtEnd() }
            onMovementEnded: pinned = atYEnd
            onContentHeightChanged: if (pinned) Qt.callLater(positionViewAtEnd)
            onHeightChanged: if (pinned) Qt.callLater(positionViewAtEnd)
        }

        // composer
        Rectangle {
            id: composer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: 60 + (win.attached.length > 0 ? 84 : 0)
            color: Theme.bgDark
            // what is picked to go with it: a row above the text, a tap takes one away
            ListView {
                id: picked
                visible: win.attached.length > 0
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
                height: 72
                orientation: ListView.Horizontal
                spacing: 8
                clip: true
                model: win.attached
                delegate: Rectangle {
                    id: pickedOne
                    required property string modelData
                    required property int index
                    readonly property bool picture: /\.(jpe?g|png|gif|webp|heic|bmp)$/i.test(modelData)
                    width: picture ? 72 : Math.min(180, pickedName.implicitWidth + 44)
                    height: 72
                    radius: 10
                    color: Theme.panel
                    clip: true
                    Image {
                        visible: pickedOne.picture
                        anchors.fill: parent
                        source: pickedOne.picture ? "file://" + pickedOne.modelData : ""
                        asynchronous: true
                        autoTransform: true
                        fillMode: Image.PreserveAspectCrop
                        sourceSize.width: 144
                    }
                    Text {
                        id: pickedName
                        visible: !pickedOne.picture
                        anchors { left: parent.left; leftMargin: 10; right: parent.right; rightMargin: 30; verticalCenter: parent.verticalCenter }
                        text: pickedOne.modelData.split("/").pop()
                        elide: Text.ElideMiddle
                        color: Theme.fg
                        font { family: Theme.font; pixelSize: 13 }
                    }
                    Rectangle {
                        anchors { right: parent.right; top: parent.top; margins: 4 }
                        width: 22; height: 22; radius: 11
                        color: Qt.alpha(Theme.bgDark, 0.8)
                        Text { anchors.centerIn: parent; text: "󰅖"; color: Theme.fg; font { family: Theme.font; pixelSize: 12 } }
                    }
                    TapHandler {
                        onTapped: {
                            const all = win.attached.slice()
                            all.splice(pickedOne.index, 1)
                            win.attached = all
                        }
                    }
                }
            }
            // pictures to send with it: the phone's chooser (the pictures, or the folders)
            Rectangle {
                id: attachBtn
                anchors { left: parent.left; leftMargin: 8; bottom: parent.bottom; bottomMargin: 10 }
                width: 40; height: 40; radius: 20
                color: attachTap.pressed ? Theme.line : "transparent"
                Text { anchors.centerIn: parent; text: "󰁦"; color: Theme.muted; font { family: Theme.font; pixelSize: 20 } }
                TapHandler { id: attachTap; onTapped: picker.open(qsTr("Send with the message"), true, false, ["image/*"]) }
            }
            TextInput {
                id: body
                anchors { left: attachBtn.right; leftMargin: 6; right: sendBtn.left; rightMargin: 10
                          verticalCenter: sendBtn.verticalCenter }
                color: Theme.fg; font { family: Theme.font; pixelSize: 16 }
                wrapMode: TextInput.Wrap
                // Enter sends (a keyboard's, and the on-screen one's), Shift+Enter is a new line
                Keys.onReturnPressed: (event) => {
                    if (event.modifiers & Qt.ShiftModifier)
                        event.accepted = false
                    else
                        sendBtn.send()
                }
                Keys.onEnterPressed: (event) => sendBtn.send()
                Text { visible: parent.text === ""; text: qsTr("Message"); color: Theme.muted; font: parent.font }
            }
            Rectangle {
                id: sendBtn
                anchors { right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 10 }
                width: 56; height: 40; radius: 20
                // (a new one: to what is typed if it is a number; a name is for picking a contact)
                readonly property string to: win.open !== "" ? win.open
                    : /^\+?[0-9 -]{3,}$/.test(win.compose.trim()) ? win.compose.trim().replace(/[ -]/g, "") : ""
                enabled: (body.text !== "" || win.attached.length > 0) && to !== ""
                color: enabled ? Theme.accent : Theme.line
                Text { anchors.centerIn: parent; text: qsTr("Send"); color: Theme.bg; font { family: Theme.font; pixelSize: 13; bold: true } }
                function send() {
                    if (!sendBtn.enabled) return
                    if (win.attached.length > 0)
                        tel.sendPictures(sendBtn.to, body.text, win.attached)
                    else
                        tel.sendMessage(sendBtn.to, body.text)
                    win.attached = []
                    if (win.compose !== "") { win.open = sendBtn.to; win.compose = "" }
                    body.text = ""
                    win.reload()
                }
                TapHandler { onTapped: sendBtn.send() }
            }
        }
    }
}

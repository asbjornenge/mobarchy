pragma ComponentBehavior: Bound

import QtQuick

// The tabs as cards, two to a row: each with a picture of its page as it was last shown (a
// tab not shown since the start has its icon and title only). Tap one to go to it, its
// cross closes it, and the button at the bottom opens a new one.
//
// The page shrinks into its card as the list opens (open(true)), and the card's picture
// grows to fill the screen as one is chosen: the page itself takes over from it then.
Rectangle {
    id: view
    property var tabs: []            // the tabs' views; each one's `shot`: its picture
    property int current: 0
    signal pick(int index)
    signal close(int index)
    signal newTab()
    signal done()

    color: Theme.bg
    visible: false
    MouseArea { anchors.fill: parent }  // (the page and its bar below take no taps)

    readonly property int zoomDuration: 240

    // Shown; from the page in front, shrinking into its card (its picture just taken)
    function open(fromPage) {
        visible = true
        grid.positionViewAtIndex(current, GridView.Contain)
        const tab = tabs[current]
        if (!fromPage || !tab || !tab.shot)
            return
        zoom.source = tab.shot.url
        zoom.place(Qt.rect(0, 0, view.width, view.height))
        zoom.visible = true
        grid.opacity = 0
        // (where its card is, once the grid has laid it out)
        Qt.callLater(() => {
            const r = view.thumbRect(view.current)
            if (!r) {
                zoom.visible = false
                grid.opacity = 1
                return
            }
            zoom.animateTo(r, () => zoom.visible = false)
            gridIn.restart()
        })
    }
    // A card chosen: its picture grows to the screen, then the page is shown
    function choose(index) {
        const tab = tabs[index]
        const r = thumbRect(index)
        if (!tab || !tab.shot || !r) {
            pick(index)
            return
        }
        zoom.source = tab.shot.url
        zoom.place(r)
        zoom.visible = true
        gridOut.restart()
        zoom.animateTo(Qt.rect(0, 0, view.width, view.height), () => {
            view.pick(index)
            zoom.visible = false
            grid.opacity = 1
        })
    }
    // a card's picture, in the view's coordinates
    function thumbRect(index) {
        const cell = grid.itemAtIndex(index)
        if (!cell || !cell.thumb.visible)
            return null
        const p = cell.thumb.mapToItem(view, 0, 0)
        return Qt.rect(p.x, p.y, cell.thumb.width, cell.thumb.height)
    }

    // the cards: one for each tab, in the tabs' order (what a card shows is its tab's, by
    // its place)
    ListModel { id: cards }
    property var carded: []
    onTabsChanged: sync()
    Component.onCompleted: sync()
    function sync() {
        const was = carded, now = tabs
        const same = (a, b) => a.length === b.length && a.every((t, k) => t === b[k])
        if (same(was, now))
            return
        carded = now.slice()
        // one gone: its card out
        if (was.length === now.length + 1) {
            let i = 0
            while (i < now.length && was[i] === now[i])
                i++
            if (same(was.slice(i + 1), now.slice(i))) {
                cards.remove(i)
                return
            }
        }
        // one more at the end: a card for it
        if (now.length === was.length + 1 && same(was, now.slice(0, was.length))) {
            cards.append({ card: 0 })
            return
        }
        cards.clear()
        for (let k = 0; k < now.length; k++)
            cards.append({ card: 0 })
    }

    GridView {
        id: grid
        anchors { fill: parent; margins: 12; bottomMargin: 88 }
        clip: true
        currentIndex: -1
        cellWidth: width / (width > 700 ? 3 : 2)
        // (a picture of the page: about a phone screen's shape)
        cellHeight: cellWidth * 1.6
        // A card for each tab, kept in step with the tabs one change at a time (view.sync):
        // a tab closed is a card taken out, which goes small and away while the ones after it
        // slide into its place, and the view stays where it was looked at. (With the tabs'
        // number for a model every card was made anew at each change: no card to see go,
        // and the view back at the top.)
        model: cards
        remove: Transition {
            ParallelAnimation {
                NumberAnimation { property: "scale"; to: 0.7; duration: 200; easing.type: Easing.OutCubic }
                NumberAnimation { property: "opacity"; to: 0; duration: 200; easing.type: Easing.OutCubic }
            }
        }
        removeDisplaced: Transition {
            NumberAnimation { properties: "x,y"; duration: view.zoomDuration; easing.type: Easing.OutCubic }
        }
        add: Transition {
            ParallelAnimation {
                NumberAnimation { property: "scale"; from: 0.7; to: 1; duration: 200; easing.type: Easing.OutCubic }
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 200; easing.type: Easing.OutCubic }
            }
        }
        maximumFlickVelocity: Theme.flickVelocity
        flickDeceleration: Theme.flickDeceleration
        delegate: Item {
            id: cell
            required property int index
            // (on its way out, closed by its cross: what it showed, kept; its tab is gone)
            property bool leaving: false
            property var kept: null
            readonly property var tab: leaving ? kept : view.tabs[index]
            function leave() {
                const t = view.tabs[index]
                kept = t ? ({ title: t.title, icon: t.icon, url: t.url, shot: t.shot ? ({ url: t.shot.url }) : null }) : null
                leaving = true
            }
            readonly property alias thumb: thumb
            width: grid.cellWidth; height: grid.cellHeight
            Rectangle {
                id: frame
                anchors { fill: parent; margins: 6 }
                radius: 16
                color: Theme.panel
                border { color: cell.index === view.current ? Theme.accent : Theme.line
                         width: cell.index === view.current ? 3 : 1 }
                clip: true
                Row {
                    id: head
                    anchors { left: parent.left; right: parent.right; top: parent.top
                              leftMargin: 12; rightMargin: 40; topMargin: 12 }
                    spacing: 8
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18; height: 18
                        source: cell.tab ? cell.tab.icon : ""
                        sourceSize: Qt.size(36, 36)
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: head.width - 26
                        text: cell.tab ? (cell.tab.title || qsTr("New tab")) : ""
                        color: Theme.fg
                        elide: Text.ElideRight
                        font { family: Theme.font; pixelSize: 13; bold: true }
                    }
                }
                // the page as last shown
                Image {
                    id: thumb
                    visible: !!(cell.tab && cell.tab.shot)
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom
                              top: head.bottom; topMargin: 10; margins: 3 }
                    source: visible ? cell.tab.shot.url : ""
                    fillMode: Image.PreserveAspectCrop
                    verticalAlignment: Image.AlignTop
                    smooth: true
                }
                // not shown yet since the start: the title, larger, and the site
                Column {
                    visible: !thumb.visible
                    anchors { left: parent.left; right: parent.right; top: head.bottom; margins: 12 }
                    spacing: 8
                    Text {
                        width: parent.width
                        text: cell.tab ? (cell.tab.title || qsTr("New tab")) : ""
                        color: Theme.fg
                        wrapMode: Text.Wrap; maximumLineCount: 5; elide: Text.ElideRight
                        font { family: Theme.font; pixelSize: 15; bold: true }
                    }
                    Text {
                        width: parent.width
                        text: cell.tab && cell.tab.url.toString() ? new URL(cell.tab.url.toString()).hostname : ""
                        color: Theme.muted; elide: Text.ElideRight
                        font { family: Theme.font; pixelSize: 12 }
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: view.choose(cell.index) }
                Text {
                    anchors { right: parent.right; top: parent.top; margins: 10 }
                    text: "󰅖"; color: Theme.muted
                    font { family: Theme.font; pixelSize: 20 }
                    MouseArea {
                        anchors { fill: parent; margins: -14 }
                        onClicked: {
                            const i = cell.index
                            cell.leave()
                            view.close(i)
                        }
                    }
                }
            }
        }
    }

    NumberAnimation { id: gridIn; target: grid; property: "opacity"; to: 1; duration: view.zoomDuration; easing.type: Easing.OutCubic }
    NumberAnimation { id: gridOut; target: grid; property: "opacity"; to: 0; duration: view.zoomDuration; easing.type: Easing.InCubic }

    // a page's picture between the screen and its card
    Image {
        id: zoom
        visible: false
        z: 10
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
        smooth: true
        clip: true
        property var then: null
        function place(r) {
            zoomAnim.stop()
            x = r.x; y = r.y; width = r.width; height = r.height
        }
        function animateTo(r, done) {
            then = done
            toX.to = r.x; toY.to = r.y; toW.to = r.width; toH.to = r.height
            zoomAnim.restart()
        }
        ParallelAnimation {
            id: zoomAnim
            NumberAnimation { id: toX; target: zoom; property: "x"; duration: view.zoomDuration; easing.type: Easing.OutCubic }
            NumberAnimation { id: toY; target: zoom; property: "y"; duration: view.zoomDuration; easing.type: Easing.OutCubic }
            NumberAnimation { id: toW; target: zoom; property: "width"; duration: view.zoomDuration; easing.type: Easing.OutCubic }
            NumberAnimation { id: toH; target: zoom; property: "height"; duration: view.zoomDuration; easing.type: Easing.OutCubic }
            onFinished: {
                const done = zoom.then
                zoom.then = null
                if (done)
                    done()
            }
        }
    }

    Row {
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 16 }
        spacing: 16
        Rectangle {
            width: 160; height: 52; radius: 26
            color: newTap.pressed ? Theme.line : Theme.accent
            Text {
                anchors.centerIn: parent
                text: "󰐕  " + qsTr("New tab"); color: Theme.bg
                font { family: Theme.font; pixelSize: 15; bold: true }
            }
            MouseArea { id: newTap; anchors.fill: parent; onClicked: view.newTab() }
        }
        Rectangle {
            width: 120; height: 52; radius: 26
            color: doneTap.pressed ? Theme.line : Theme.panel
            Text {
                anchors.centerIn: parent
                text: qsTr("Done"); color: Theme.fg
                font { family: Theme.font; pixelSize: 15 }
            }
            MouseArea { id: doneTap; anchors.fill: parent; onClicked: view.choose(view.current) }
        }
    }
}

import QtQuick

// Back (or forward), as on Android: a swipe in from the left edge (or the right). A bubble
// with an arrow follows the finger in, and lights up once it has come far enough; let go
// then, and `go` is emitted. With nowhere to go (enabled_ false) the bubble still comes,
// dimmed, and nothing happens.
// It only watches (a PointHandler's passive grab, as PullRefresh): every touch goes to the
// page as before, a tap at the edge too. It was a touch area over the edge that took every
// touch starting there, and a web app's menus along its sides could not be tapped
// (2026-11-22). A swipe in from the edge goes to the page as well (it mostly does nothing
// there); what makes it a "back" is coming in far, or fast, from the very edge.
Item {
    id: edge

    signal go()
    property bool enabled_: true
    // the right edge (forward) instead of the left (back)
    property bool fromRight: false
    // where a swipe has to start: this close to the edge
    readonly property real strip: 40      // (as wide as it was: watching, it takes no taps from the page)
    // how far the finger has to come
    readonly property real far: 56
    // ...or less than that, come fast: a flick in from the edge
    readonly property real flickFar: 24
    readonly property real flickSpeed: 700      // px/s inward

    anchors.fill: parent

    property bool tracking: false       // this touch began at the edge
    property real startX: 0
    property real fingerX: 0
    property real fingerY: 0
    property real speed: 0
    function inward(x) { return fromRight ? startX - x : x - startX }
    readonly property real pulled: tracking ? Math.max(0, inward(fingerX)) : 0
    readonly property bool enough: enabled_ && pulled >= far

    PointHandler {
        id: finger
        acceptedDevices: PointerDevice.TouchScreen
        onActiveChanged: {
            if (active) {
                const x = point.position.x
                edge.tracking = edge.fromRight ? x >= edge.width - edge.strip : x <= edge.strip
                edge.startX = x
                edge.fingerX = x
                edge.fingerY = point.position.y
                edge.speed = 0
                return
            }
            const come = edge.inward(edge.fingerX)
            if (edge.tracking && edge.enabled_
                    && (come >= edge.far || (come >= edge.flickFar && edge.speed >= edge.flickSpeed)))
                edge.go()
            edge.tracking = false
        }
        onPointChanged: {
            if (!active || !edge.tracking)
                return
            edge.fingerX = point.position.x
            edge.fingerY = point.position.y
            edge.speed = edge.fromRight ? -point.velocity.x : point.velocity.x
        }
    }

    // the bubble, at the finger's height
    Rectangle {
        id: bubble
        readonly property real t: Math.min(1, edge.pulled / edge.far)
        visible: edge.pulled > 4
        width: 44; height: 44; radius: 22
        x: edge.fromRight ? edge.width - t * (width + 14) : -width + t * (width + 14)
        y: edge.fingerY - height / 2
        color: edge.enough ? Theme.accent : Theme.panel
        border.color: Theme.line
        opacity: (edge.enabled_ ? 0.4 + 0.6 * t : 0.5 * t)
        scale: 0.7 + 0.3 * t
        Behavior on color { ColorAnimation { duration: 120 } }
        Text {
            anchors.centerIn: parent
            text: edge.fromRight ? "󰁔" : "󰁍"
            color: edge.enough ? Theme.bg : Theme.fg
            font { family: Theme.font; pixelSize: 22 }
        }
    }
}

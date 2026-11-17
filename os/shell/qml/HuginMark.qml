import QtQuick
import QtQuick.Shapes

// Hugin's mark, drawn: the paper plane folded as a raven (the app's icon, org.mobarchy.Mail.svg).
// `drawn` (0..1) draws it out: its outline first, then its two folds; `flying`, it is whole
// and on its way: it bobs, and a light runs through its folds. Used where the mail is
// pulled down to be fetched.
Item {
    id: mark

    property real drawn: 1
    property bool armed: false
    property bool flying: false

    // (the icon is drawn in a box of 128)
    readonly property real k: Math.min(width, height) / 128
    readonly property real line: 7
    // the strokes' lengths, in the icon's box
    readonly property real outlineLength: 384.2
    readonly property real foldLength: 85

    property real wave: 0
    NumberAnimation on wave {
        running: mark.flying
        from: 0; to: 1
        duration: 1100
        loops: Animation.Infinite
    }
    // what is drawn of each stroke: the outline over the first two thirds of the pull, the
    // folds after it, one behind the other
    function part(from, to) { return Math.max(0, Math.min(1, (drawn - from) / (to - from))) }
    readonly property real outline: flying ? 1 : part(0, 0.65)
    readonly property real fold1: flying ? 1 : part(0.55, 0.85)
    readonly property real fold2: flying ? 1 : part(0.7, 1)
    function glow(at) { return flying ? 0.4 + 0.6 * (0.5 + 0.5 * Math.cos(2 * Math.PI * (wave - at))) : (armed ? 1 : 0.6) }

    Shape {
        id: shape
        width: 128; height: 128
        scale: mark.k
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        // on its way: up and down a little, nose first
        transform: Translate {
            y: mark.flying ? 5 * Math.sin(2 * Math.PI * mark.wave) : 0
            x: mark.flying ? 3 * Math.cos(2 * Math.PI * mark.wave) : 0
        }

        ShapePath {
            strokeWidth: mark.line
            strokeColor: Qt.alpha(Theme.fg, mark.glow(0))
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            strokeStyle: mark.outline >= 1 ? ShapePath.SolidLine : ShapePath.DashLine
            dashPattern: [Math.max(0.01, mark.outlineLength * mark.outline / mark.line), 1000]
            startX: 118; startY: 16
            PathLine { x: 10; y: 52 }
            PathLine { x: 28; y: 62 }
            PathLine { x: 16; y: 76 }
            PathLine { x: 60; y: 72 }
            PathLine { x: 52; y: 104 }
            PathLine { x: 70; y: 86 }
            PathLine { x: 88; y: 110 }
            PathLine { x: 118; y: 16 }
        }
        ShapePath {
            strokeWidth: mark.fold1 > 0 ? mark.line : 0
            strokeColor: Qt.alpha("#7aa2f7", mark.fold1 > 0 ? mark.glow(0.33) : 0)
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            startX: 60; startY: 72
            PathLine { x: 60 + 58 * mark.fold1; y: 72 - 56 * mark.fold1 }
        }
        ShapePath {
            strokeWidth: mark.fold2 > 0 ? mark.line : 0
            strokeColor: Qt.alpha("#bb9af7", mark.fold2 > 0 ? mark.glow(0.66) : 0)
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            startX: 70; startY: 86
            PathLine { x: 70 + 48 * mark.fold2; y: 86 - 70 * mark.fold2 }
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick
import Mobarchy.Shell
import "calc.js" as Calc

// Calculator: what is typed above, the answer under it as it is typed, the keys below.
// Arithmetic as a calculator's (calc.js: no eval; "200+10%" is 220), the locale's decimal
// point, a hardware keyboard's keys too. The answer held: copied. Its own window
// (mobarchy-shell --calculator).
Window {
    id: win

    visible: true
    title: qsTr("Calculator")
    color: Theme.bg

    Clipboard { id: clipboard }

    readonly property string point: Qt.locale().decimalPoint
    readonly property string group: Qt.locale().groupSeparator === " " || Qt.locale().groupSeparator === "" ? " "
                                                                                                                : Qt.locale().groupSeparator
    // what is typed ("." for the decimal point, × ÷ − for the operators)
    property string expr: ""
    // "=" pressed: the answer is what is typed now; a digit starts anew, an operator goes on
    property bool done: false
    property string error: ""
    readonly property var preview: Calc.preview(expr)

    function format(v) { return Calc.format(v, point, group) }
    readonly property string last: expr.length ? expr[expr.length - 1] : ""
    function isOp(c) { return "+−×÷".indexOf(c) >= 0 }
    // the number being typed (after the last operator or parenthesis)
    readonly property string number: { const m = expr.match(/[0-9.]*$/); return m ? m[0] : "" }

    function type(k) {
        error = ""
        if (done) {
            done = false
            if (/[0-9.(]/.test(k))
                expr = ""
        }
        if (/[0-9]/.test(k)) {
            if (last === ")" || last === "%")
                expr += "×"
            if (number === "0")              // (no leading zeros: "05" is 5)
                expr = expr.slice(0, -1)
            expr += k
        } else if (k === ".") {
            if (number.indexOf(".") >= 0)
                return
            if (last === ")" || last === "%")
                expr += "×"
            expr += number === "" ? "0." : "."
        } else if (isOp(k)) {
            if (expr === "" && k !== "−")
                expr = "0"
            if (isOp(last)) {
                // a minus after × or ÷ is a negative number; any other operator replaces
                if (k === "−" && (last === "×" || last === "÷"))
                    expr += k
                else
                    expr = expr.replace(/[+−×÷]+$/, "") + k
            } else if (last === "(" && k !== "−") {
                return
            } else {
                expr += k
            }
        } else if (k === "%") {
            if (/[0-9)]/.test(last))
                expr += "%"
        } else if (k === "(" || k === ")") {
            expr += k
        } else if (k === "()") {
            // a parenthesis opened, or closed when one is open and something is in it
            const open = (expr.match(/\(/g) || []).length - (expr.match(/\)/g) || []).length
            if (open > 0 && /[0-9)%]/.test(last))
                expr += ")"
            else
                expr += (/[0-9)%]/.test(last) ? "×(" : "(")
        }
    }
    function backspace() {
        error = ""
        done = false
        expr = expr.slice(0, -1)
    }
    function clear() {
        error = ""
        done = false
        expr = ""
    }
    function equals() {
        if (expr === "")
            return
        let t = expr.replace(/[+−×÷(]+$/, "")
        const open = (t.match(/\(/g) || []).length - (t.match(/\)/g) || []).length
        for (let i = 0; i < open; i++)
            t += ")"
        try {
            const v = Calc.evaluate(t)
            // (the answer typed in: as many digits as it shows)
            expr = String(Number(v.toPrecision(12))).replace("-", "−")
            if (expr.indexOf("e") >= 0)
                expr = String(v)
            done = true
        } catch (e) {
            error = e.message === "zero" ? qsTr("Can't divide by zero") : qsTr("That is not a calculation")
        }
    }

    // a hardware keyboard
    Item {
        focus: true
        Keys.onPressed: (event) => {
            const t = event.text
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || t === "=")
                win.equals()
            else if (event.key === Qt.Key_Backspace)
                win.backspace()
            else if (event.key === Qt.Key_Escape || event.key === Qt.Key_Delete)
                win.clear()
            else if (/^[0-9]$/.test(t))
                win.type(t)
            else if (t === "," || t === ".")
                win.type(".")
            else if (t === "+")
                win.type("+")
            else if (t === "-")
                win.type("−")
            else if (t === "*" || t === "x")
                win.type("×")
            else if (t === "/")
                win.type("÷")
            else if (t === "%" || t === "(" || t === ")")
                win.type(t)
            else
                return
            event.accepted = true
        }
    }

    // --- what is typed, and the answer -------------------------------------------------------
    Item {
        id: screen
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: keys.top
                  margins: 24; topMargin: 48 }

        Text {
            id: typed
            anchors { right: parent.right; left: parent.left; bottom: answer.top; bottomMargin: 10 }
            horizontalAlignment: Text.AlignRight
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 4
            elide: Text.ElideLeft
            text: win.expr === "" ? "0" : Calc.shown(win.expr, win.point)
            color: win.done ? Theme.accent : Theme.fg
            font { family: Theme.font; pixelSize: win.expr.length > 14 ? 36 : 54 }
            Behavior on font.pixelSize { NumberAnimation { duration: 120 } }
        }
        Text {
            id: answer
            anchors { right: parent.right; left: parent.left; bottom: parent.bottom; bottomMargin: 8 }
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideLeft
            text: win.error !== "" ? win.error
                  : win.done ? qsTr("Hold to copy")
                  : win.preview !== null && /[+−×÷%(]/.test(win.expr) ? "= " + win.format(win.preview) : " "
            color: win.error !== "" ? Theme.red : Theme.muted
            font { family: Theme.font; pixelSize: win.done ? 14 : 28 }
        }
        // held: the answer (or what it comes to so far) to the clipboard
        TapHandler {
            onLongPressed: {
                const v = win.done ? Calc.evaluate(win.expr) : win.preview
                if (v === null || v === undefined)
                    return
                clipboard.setText(win.format(v).replace(/[   ]/g, ""))
                copied.restart()
            }
        }
        Rectangle {
            visible: copied.running
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top }
            width: copiedText.implicitWidth + 28; height: 36; radius: 18
            color: Theme.panel
            Text {
                id: copiedText
                anchors.centerIn: parent
                text: qsTr("Copied")
                color: Theme.fg
                font { family: Theme.font; pixelSize: 14 }
            }
            Timer { id: copied; interval: 1400 }
        }
    }

    // --- the keys -----------------------------------------------------------------------------
    Grid {
        id: keys
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 16; bottomMargin: 28 }
        columns: 4
        spacing: 12
        readonly property real size: Math.min((width - 3 * spacing) / 4, (win.height * 0.62 - 4 * spacing) / 5)
        height: 5 * size + 4 * spacing

        Repeater {
            model: [
                { k: "AC", kind: "fn" }, { k: "()", kind: "fn" }, { k: "%", kind: "fn" }, { k: "÷", kind: "op" },
                { k: "7" }, { k: "8" }, { k: "9" }, { k: "×", kind: "op" },
                { k: "4" }, { k: "5" }, { k: "6" }, { k: "−", kind: "op" },
                { k: "1" }, { k: "2" }, { k: "3" }, { k: "+", kind: "op" },
                { k: "0" }, { k: ".", kind: "num" }, { k: "⌫", kind: "fn" }, { k: "=", kind: "eq" }
            ]
            delegate: Rectangle {
                id: key
                required property var modelData
                readonly property string kind: modelData.kind ?? "num"
                width: (keys.width - 3 * keys.spacing) / 4
                height: keys.size
                radius: height / 2
                color: tap.pressed ? Qt.lighter(base, 1.25) : base
                readonly property color base: kind === "eq" ? Theme.accent
                                            : kind === "op" ? Qt.alpha(Theme.accent, 0.22)
                                            : kind === "fn" ? Theme.line : Theme.panel
                Behavior on color { ColorAnimation { duration: 90 } }
                Text {
                    anchors.centerIn: parent
                    text: key.modelData.k === "." ? win.point : key.modelData.k
                    color: key.kind === "eq" ? Theme.bg : key.kind === "op" ? Theme.accent : Theme.fg
                    font { family: Theme.font; pixelSize: key.kind === "fn" ? 24 : 32 }
                }
                TapHandler {
                    id: tap
                    onTapped: {
                        const k = key.modelData.k
                        if (k === "AC") win.clear()
                        else if (k === "⌫") win.backspace()
                        else if (k === "=") win.equals()
                        else win.type(k)
                    }
                    // held, ⌫ clears it all
                    onLongPressed: if (key.modelData.k === "⌫") win.clear()
                }
            }
        }
    }
}

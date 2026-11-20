// The calculator's arithmetic (CalculatorApp.qml), without the screen: an expression as the
// keys typed it ("12.5×(3+4)−10%", "." for the decimal point, × ÷ − for the operators) read
// as arithmetic is, not as JavaScript (nothing is eval'ed). Percent as on a calculator:
// "200+10%" is 220, "50×10%" is 5.

function tokens(s) {
    const out = [];
    let i = 0;
    while (i < s.length) {
        const c = s[i];
        if ((c >= "0" && c <= "9") || c === ".") {
            let j = i;
            while (j < s.length && ((s[j] >= "0" && s[j] <= "9") || s[j] === "."))
                j++;
            const text = s.slice(i, j);
            if ((text.match(/\./g) || []).length > 1 || text === ".")
                throw new Error("number");
            out.push({ t: "n", v: parseFloat(text) });
            i = j;
        } else if ("+−×÷()%".indexOf(c) >= 0) {
            out.push({ t: c });
            i++;
        } else if (c === "-") {
            out.push({ t: "−" });
            i++;
        } else if (c === "*") {
            out.push({ t: "×" });
            i++;
        } else if (c === "/") {
            out.push({ t: "÷" });
            i++;
        } else if (c === " ") {
            i++;
        } else {
            throw new Error("character");
        }
    }
    return out;
}

// The value of an expression; throws on one that is not (yet) one. Division by zero: an
// Error whose message is "zero".
function evaluate(s) {
    const tk = tokens(s);
    let p = 0;
    const peek = () => tk[p] ? tk[p].t : null;

    function primary() {
        const t = tk[p];
        if (!t)
            throw new Error("end");
        if (t.t === "n") {
            p++;
            return { v: t.v, pct: false };
        }
        if (t.t === "(") {
            p++;
            const v = expr();
            if (peek() !== ")")
                throw new Error("paren");
            p++;
            return { v: v, pct: false };
        }
        throw new Error("unexpected");
    }
    function factor() {
        if (peek() === "−") {
            p++;
            const f = factor();
            return { v: -f.v, pct: f.pct };
        }
        if (peek() === "+") {
            p++;
            return factor();
        }
        let f = primary();
        while (peek() === "%") {
            p++;
            f = { v: f.v / 100, pct: true };
        }
        return f;
    }
    // a term: factors multiplied, divided, or side by side ("2(3)" is 2×3)
    function term() {
        let f = factor();
        let single = true;
        for (;;) {
            const op = peek();
            if (op === "×" || op === "÷") {
                p++;
                const g = factor();
                if (op === "÷" && g.v === 0)
                    throw new Error("zero");
                f = { v: op === "×" ? f.v * g.v : f.v / g.v, pct: false };
                single = false;
            } else if (op === "(" || (op === "n" && tk[p - 1] && tk[p - 1].t === ")")) {
                const g = factor();
                f = { v: f.v * g.v, pct: false };
                single = false;
            } else {
                break;
            }
        }
        return { v: f.v, pct: single && f.pct };
    }
    function expr() {
        let v = term().v;
        for (;;) {
            const op = peek();
            if (op !== "+" && op !== "−")
                break;
            p++;
            const t = term();
            // "a + b%": b percent of a
            const rhs = t.pct ? v * t.v : t.v;
            v = op === "+" ? v + rhs : v - rhs;
        }
        return v;
    }

    const v = expr();
    if (p !== tk.length)
        throw new Error("trailing");
    if (!isFinite(v))
        throw new Error("range");
    return v;
}

// What is typed so far, as far as it can be worked out: open parentheses closed, an
// operator at the end left out. null if nothing can be.
function preview(s) {
    let t = s.replace(/[+−×÷(]+$/, "");
    if (t === "" || !/[0-9]/.test(t))
        return null;
    const open = (t.match(/\(/g) || []).length - (t.match(/\)/g) || []).length;
    for (let i = 0; i < open; i++)
        t += ")";
    try {
        return evaluate(t);
    } catch (e) {
        return null;
    }
}

// A number as the screen shows it: twelve significant digits at most (0.1+0.2 is 0.3), the
// decimal point and the thousands' separator given (a locale's), and in powers of ten when
// it is very large or very small.
function format(v, point, group) {
    if (v === 0)
        return "0";
    const a = Math.abs(v);
    if (a >= 1e15 || a < 1e-9) {
        const [m, e] = v.toExponential(9).split("e");
        const mantissa = m.replace(/\.?0+$/, "").replace(".", point);
        return mantissa + "×10^" + Number(e);
    }
    let s = String(Number(v.toPrecision(12)));
    if (s.indexOf("e") >= 0)
        s = Number(s).toFixed(12).replace(/\.?0+$/, "");
    const neg = s[0] === "-";
    if (neg)
        s = s.slice(1);
    let [int, frac] = s.split(".");
    int = int.replace(/\B(?=(\d{3})+(?!\d))/g, group);
    return (neg ? "−" : "") + int + (frac ? point + frac : "");
}

// An expression as the screen shows it: the locale's decimal point.
function shown(s, point) {
    return s.replace(/\./g, point);
}

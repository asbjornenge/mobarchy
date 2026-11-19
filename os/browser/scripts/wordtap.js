// Bifrost, every page: a word tapped twice is selected, as a long press does, and the phone's
// copy bubble comes for it (the selection is the primary selection the shell follows). Not on
// links, buttons or form controls, which a second tap is for.
(function () {
    if (window.__mobarchyWordTap)
        return;
    window.__mobarchyWordTap = true;
    const Interval = 350;   // ms between the taps
    const Slop = 30;        // px the second may be from the first
    const segmenter = typeof Intl !== "undefined" && Intl.Segmenter
        ? new Intl.Segmenter(document.documentElement.lang || undefined, { granularity: "word" }) : null;
    let last = null;

    function skip(el) {
        return !el || el.closest("a[href], button, input, select, textarea, label, summary, [role=button], [role=link]");
    }

    function selectWordAt(x, y) {
        const range = document.caretRangeFromPoint(x, y);
        if (!range || range.startContainer.nodeType !== Node.TEXT_NODE)
            return false;
        const node = range.startContainer, text = node.data, at = range.startOffset;
        let start = -1, end = -1;
        if (segmenter) {
            for (const seg of segmenter.segment(text)) {
                if (at >= seg.index && at <= seg.index + seg.segment.length && seg.isWordLike) {
                    start = seg.index;
                    end = seg.index + seg.segment.length;
                    break;
                }
            }
        } else {
            const word = /[\p{L}\p{N}_'-]/u;
            start = end = at;
            while (start > 0 && word.test(text[start - 1])) start--;
            while (end < text.length && word.test(text[end])) end++;
        }
        if (start < 0 || end <= start)
            return false;
        const word = document.createRange();
        word.setStart(node, start);
        word.setEnd(node, end);
        const sel = window.getSelection();
        sel.removeAllRanges();
        sel.addRange(word);
        return true;
    }

    document.addEventListener("touchend", function (e) {
        if (e.touches.length || e.changedTouches.length !== 1) {
            last = null;
            return;
        }
        const t = e.changedTouches[0], now = Date.now();
        if (last && now - last.at < Interval && Math.hypot(t.clientX - last.x, t.clientY - last.y) < Slop) {
            last = null;
            if (!skip(document.elementFromPoint(t.clientX, t.clientY)) && selectWordAt(t.clientX, t.clientY))
                e.preventDefault();     // (no zoom, no click: the word is what the taps were for)
            return;
        }
        last = { at: now, x: t.clientX, y: t.clientY };
    }, { capture: true, passive: false });
})();

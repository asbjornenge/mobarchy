# 0056: Copy and paste where the finger is held

- Status: accepted (2026-11-10)
- Date: 2026-11-10

## Context

Copying was a "Kopier" pill over the bottom of the screen when text was selected, pasting a
button in the keyboard's strip (ADR 0016). The owner didn't like the button in the keyboard,
and asked for what phones have: hold a finger, copy; hold a finger, paste; the same in every
app. Each toolkit has a menu of its own for this (GTK's popover, Chromium's bar and its
desktop context menu, Qt Quick none), all different, some not made for a finger.

## Decision

- **One bubble, the shell's, beside the finger** (os/shell/qml/EditBubble.qml). Hold a finger
  still in an app and it offers what can be done there: "Lim inn" where a text field has
  the focus and something is copied (and the earlier copies, behind a button), "Kopier" when
  text is selected, "Klipp ut" when that is in a field.
- **What it knows, and from where:**
  - the hold, from Hyprland: Mobarchy's plugin says "mobarchyhold>>MONITOR,x,y" on the event
    socket when one finger has been still for `plugin:mobarchy:hold_ms` (450) on a window.
    The touch itself goes on to the app untouched. The shell can't see touches on other
    clients' windows, and the compositor is where every toolkit's meet;
  - the text field, from the input method (it is active);
  - the selection, from the primary selection (most apps select the word held, and say so
    there; the shell's own views offer theirs);
  - the clipboard is the shell's own (ADR 0016: it keeps what is copied).
- **Pasting is the text typed into the field** through the input method, as the keyboard's
  button did: it works wherever typing does. Cutting is copying and a backspace.
- **A touch elsewhere takes it away**: the plugin also says when a finger is lifted from an
  app after a touch that was no hold ("mobarchytouch>>"). Without it the bubble stayed its
  six seconds after the owner had let go of the selection or looked elsewhere.
- **A selection made otherwise** (handles dragged, a keyboard) brings the bubble up where
  the finger was last held, or over the bottom of the screen.
- **The keyboard's paste button and the pill are gone.** In Bifrost and its web apps the
  page's own menus stay away from text (the context menu in a field and on selected text,
  the bar over a touch selection): on a link or a picture the context menu still comes.
- **Ctrl+C and Ctrl+V** are the apps' own, as before; what made them fail between apps was
  the clipboard dying with, or frozen in, the app copied from (fixed in ADR 0016's addition).

- **A text input made by the app in front is told it is in front** (the plugin, 2026-11-11).
  Hyprland says so only when the keyboard's focus changes; an app that makes its text input
  after its window has the focus (a web app just started) was never told, and the input
  method stayed off for it until the owner switched away and back: no paste in the bubble,
  and the emoji picker's "tap a text field first" with the cursor in one.

## Consequences

- Apps of other toolkits still show their own menus beside the bubble (GTK's popover).
- A picture on the clipboard is pasted by the app's own Ctrl+V, not by the bubble (which
  types text).
- The keyboard's panel of earlier copies is no longer reachable from the keyboard; the
  bubble lists the last six.
- Seen in the simulator, in Bifrost: hold in a field, paste; hold on a word, copy, cut;
  no menus of the page's own. Not yet on the phone, and not in a GTK or a terminal app.

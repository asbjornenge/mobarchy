# 0016: Mobarchy's own on-screen keyboard, in the shell

- Status: accepted; replaces squeekboard (ADR 0006's keyboard)
- Date: 2026-10-03

## Context

squeekboard (ADR 0006) works, but the owner found it poor to type on:
- no key previews;
- a layout unlike the phones people know;
- poor Norwegian;
- no emoji.

The alternatives were:
- **Stevia** (Phosh's keyboard): GTK, built for Phosh, and doesn't look like the shell.
- **Maliit:** Qt, with little development and thin Norwegian support.

The shell is already Qt Quick (ADR 0009), in Mobarchy's theme.

## Decision

- **The shell is the session's input method.** It speaks input-method-unstable-v2 with
  the compositor:
  - When a text field gets focus (text-input-v3 in GTK, Qt, Firefox and foot), it learns
    the field's purpose and the text around the cursor.
  - It types with commit_string. (Deleting went through delete_surrounding_text at first;
    Chromium reports its text a step late and dropped the first deletion after typing, so
    BackSpace is a key now, below: every toolkit deletes a whole grapheme for it.) A report
    of the field's text that is one of the keyboard's own earlier states is a late one,
    and doesn't overwrite what the keyboard knows it typed.
- **Keys that are actions go through virtual-keyboard-unstable-v1,** with a Norwegian xkb
  keymap:
  - Return, arrows and Tab.
  - BackSpace.
  - All typing when no field speaks text-input.
- **The keyboard is QML** (`KeyboardPanel.qml`): a top-layer surface with an exclusive
  zone, so apps make room.
  - **Layout:** an iPhone-like Norwegian layout (å, ø, æ), 123 and #+= pages, and a number
    pad for digit, phone and PIN fields. Email and URL fields get @, . and /.
  - **Touch:** key previews over the finger, and keys type on release. Every finger is
    tracked on its own, for two thumbs.
  - **Holding a key:** a letter offers its accents; space moves the cursor.
  - **Shift:** shift, caps lock on double tap, and capitals at sentence starts when the
    field asks for auto-capitalization. Two spaces after a word type ". ".
  - **Emoji:** an emoji panel from Unicode's list (tools/emoji-gen → data/emoji.json), with
    recently used emoji kept, and a search: CLDR's names and keywords in Norwegian and
    English ("katt", "hjerte", "heart"), typed with the letters into a line in the strip,
    the matches beside it (data/LICENSE.unicode).
- **The clipboard is the shell's too** (wlr-data-control): it sees every text copy, and the
  keyboard's strip has a paste button (the latest copy; hold it for the last 20). (Since
  ADR 0056 copying and pasting are a bubble where the finger is held: the button and the
  "Kopier" pill below are gone.)
  - **Copying:** selecting text in an app puts it in the primary selection. The shell sees
    that and offers a "Kopier" button over the bottom of the screen for a few seconds,
    in every app, without a menu of each app's own. The shell's own conversation view
    selects the same way: hold a word, then drag the handles.
  - The history is kept in memory only. Copies a password manager marks as secret
    (x-kde-passwordManagerHint) aren't kept.
  - **What is copied is kept by the shell** (2026-11-10): it takes every copy over from the
    app it was made in, all its types (a picture too; up to 32 MB), and is who hands it to
    the app pasting. Left with its app, as Wayland has it, a copy was gone when that app was
    closed, and not to be had while it was frozen out of sight (ADR 0051): a paste in the
    next app got nothing. Seen in the simulator: a text and a 3 MB picture pasted
    after their source was gone.
  - **A copy made in one of the shell's own apps is taken over as any other** (2026-11-13).
    Messages, Phone and the rest are processes of their own with the shell's program, and
    marked their copies as the shell marks its own; the shell that keeps the copies took
    them for its own and left them where they were made, frozen a moment later: a message
    copied in Messages was not there to paste. The mark is each process's own now.
  - **A secret is taken over too** (2026-11-12), in memory alone: marked as it was, never
    written down or put in the history, and taken off the clipboard after a minute, as its
    password manager would have. It was first left with its password manager; then the
    clipboard was only as quick as that app, and with a password copied in one that did not
    answer, the shell stood two seconds at every focus of one of its windows (the owner,
    out of the house and in need of his messages: twenty times in three minutes). Seen in
    the simulator: a marked copy handed out with its app stopped, gone after a minute.
  - **What the shell offers is handed out by a thread of its own** (an event queue apart
    from Qt's, 2026-11-11). Qt in the shell reads the clipboard, waiting, whenever one of
    the shell's windows gets the keyboard; asked of the shell itself, the answer waited
    behind that read: two seconds at every return to home in which the shell drew nothing
    (home shown as it last was, at the wrong size). Before the shell kept the copies it was
    the same whenever the app copied from was frozen.
  - The agent reads and sets the clipboard through mobarchy-mcp (wl-clipboard). Reading it
    is an action, not a plain read, and isn't allowed while the phone is locked.
- squeekboard is removed from the image and the session.

## Consequences

- **Chromium** speaks text-input-v3 only with `--enable-wayland-ime
  --wayland-text-input-version=3`, so `/etc/chromium-flags.conf` sets both.
- **Qt 6.11.2** enables text-input-v3 for the whole window, not for the focused field
  (QTBUG-146211). So the keyboard came up with no field focused and stayed up after the
  field lost focus, and a field focused again didn't bring it back. Mobarchy carries
  `os/packages/qt6-base`, which is Arch Linux ARM's package plus these patches:
  - the upstream fixes, picked for 6.11 but not released;
  - one of its own (0103), so that an enable is always committed with the field's whole
    state.

  The package is built natively in the Arch Linux ARM container (`tools/pkg-build
  qt6-base`), because a cross-built Qt installs a cross build's CMake and qmake files. It
  is dropped once a Qt release has all of the patches. In the apps, a view that goes out of view is not `enabled`, so its focused field
  lets go and the keyboard goes down.
- **Room to grow:** the top strip is where word suggestions (a Norwegian dictionary, later
  the local model), dictation (the Whisper setup) and agent help will go.
- **Shell restarts:** the keyboard lives in the shell process, so a restart of the shell
  takes the keyboard with it for a second.

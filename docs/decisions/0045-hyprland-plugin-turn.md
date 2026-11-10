# 0045: A Hyprland plugin: the screen turns as the device does, and a fold keeps what is in view

- Status: accepted (tried and kept, 2026-10-28)
- Date: 2026-10-28

## Context

When the device turns, its rotation hook rewrites the monitor rules and reloads them
(ADR 0020). Hyprland applies the new transform at once and the apps redraw at the new size:
the picture jumps. The shell first hid the jump behind a black curtain, which the owner
found worse than the jump (a black blink each time).

The owner wanted the screen to turn, as a phone's does. Two ways were weighed:
- **A picture:** capture the screen before the turn and animate the still picture in the
  shell. Simple, but what turns is a stale picture, not the apps, and the shell would have
  to know about the turn before Hyprland applies it.
- **Turning what is rendered:** a compositor plugin turns each live frame as Hyprland draws
  it. More work and tied to Hyprland's (unstable) plugin API, but it is the proper way and
  needs nothing from the shell.

The owner chose the second.

## Decision

- **Mobarchy has its own Hyprland plugin**, `os/hyprland-plugin` (package
  `mobarchy-hyprland`, installed to `/usr/lib/mobarchy/hyprland/`, loaded by
  `plugin =` in `hyprland.conf`).
- **The turn:** before a config reload the plugin remembers each monitor's transform. After
  it (or a layout change), a monitor whose transform changed turns for
  `plugin:mobarchy:turn_ms` (350 ms by default). Each frame, as the last element of the
  render pass, the frame drawn so far is copied (a framebuffer blit) and drawn back turned
  by the quarter turns still left and shrunk to fit while crosswise, over black, easing
  (cubic out) round to rest.
- While turning, the monitor draws whole frames and direct scanout is blocked. A timer
  asks for frames every 8 ms until 150 ms after the turn, so the last, plain frame is
  always drawn. (Asking for the next frame from each frame lost one now and then on the
  inner screen, and the turn stopped short of rest until the screen was touched.)
- The plugin is built against one Hyprland version (`depends=("hyprland=<version>")`)
  and refuses to load against another. A Hyprland update means rebuilding it.
- The shell's curtain (`Curtain.qml`) is gone.
- **A fold** (a reload that turns one panel off and the other on, in one step inside
  Hyprland): before the first frame after it, the plugin shows the workspace that was in
  view on the monitor left, moves there the workspaces still with a monitor that is off,
  and gives the focus to the window shown. Hyprland alone shows the workspace the monitor
  had when it was last on (an app from before, then a jump when the fold script moved
  them), and with the inner panel off before the outer was on it left workspaces on the
  panel that was off. The fold script only writes the rules and reloads.

## Consequences

- The apps keep drawing through the turn: it is live, not a picture.
- Hyprland updates are pinned to the plugin: each one needs a rebuild (the API changes
  between versions, and sometimes the code with it).
- A broken plugin can take the compositor down; unloading it must leave nothing behind
  (its listeners go with it).
- The plugin is the place for further compositor work of this kind (folding, for one).

## The panel that takes over arrives (2026-11-10)

A fold showed the other panel's first frames as they came. On the phone that was a glimpse
of what the panel showed the last time it was on, a blink, then the app at its old size, laid
out again, and laid out once more as the shell's surfaces came back. The owner asked for a
change of panel animated with intent. The plugin now lets the panel that takes over arrive:

- **Black from the modeset.** Hyprland hands a modeset a buffer from the swapchain undrawn
  (`CMonitorState::ensureBufferPresent`): the panel's picture from last time, on screen for
  45 to 70 ms before the first frame. The plugin clears that buffer to black
  (`monitor.preCommit`, for a monitor that hasn't drawn since it came on).
- **Dark until all is as it should be**: the workspace that was in view, the shell's layer
  surfaces the old panel had back on this one (by namespace: Qt loses its screens at a fold
  and the shell makes them again some 400 ms later, taking their room from the app; only
  those this panel had when it was last in view, as one panel has an inset the other
  doesn't, and waiting for it was 2 s of dark at every closing), the
  window drawn at the size it has here, all of it for 60 ms, and not before
  `plugin:mobarchy:arrive_hold_ms` (250) from the first frame. Never longer than 2 s.
- **Then the picture comes forward** over `arrive_ms` (320), fading in and growing from 90 %
  onto a bigger panel (opened) or settling from 108 % onto a smaller one (closed).

The plugin says how long the dark was on Hyprland's event socket (`mobarchyarrived>>MONITOR,MS`).
On the phone: about 0.7 s opening, as long as the shell takes to bring its surfaces back.

Seen in the simulator with a second, virtual output taking over (on the real output: screen
copies such as grim's don't show the plugin's last pass), and on the phone by the owner, with
the dark held at 2 s to tell it apart.

Still open: the picture could come from where the old panel's was (a snapshot of it), not
from dark; and the shell could keep its surfaces through a fold, which would shorten the dark.

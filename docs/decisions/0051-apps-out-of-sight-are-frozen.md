# 0051: Apps out of sight are frozen

- Status: accepted (2026-11-10)
- Date: 2026-11-10

## Context

In use the phone drew about 740 mA with the home screen in front (2026-11-10): a full battery
in six hours. Thirteen apps were open, none of them in view, and they took more than a core
between them: a Chromium with four web apps at 76 %, the browser's at 45 %. Nothing stops an
app that isn't looked at from working as if it were. Android and iOS freeze them.

## Decision

- **An app with no window in view is frozen after 10 s**, with the kernel's cgroup freezer on
  its unit (every app has its own, `app-*.scope` in `app.slice`: ADR 0027). **Thawed when one of
  its windows comes into view**, and before the shell starts it again or hands it something
  (a second start hands over to the first, which has to be awake). The screen off: none is in view.
- **Not frozen:** an app that plays or records sound (its streams, by process: music, a radio
  page, a call in an app), and the apps kept running: `/usr/share/mobarchy/keep-running` (what
  others ask things of in the background: 1Password) and the owner's
  `~/.config/mobarchy/keep-running`.
- **The shell does it** (`AppFreezer`): it knows what is in view (Hyprland's windows and
  workspaces), and thaws everything when it starts and when it stops, so a shell that died
  leaves nothing frozen for good.
- Hyprland's "not responding" dialog is off: a frozen app doesn't answer, as meant.

## Consequences

- **A frozen app hears nothing:** a chat in a web app gives no notification until it is opened.
  Other phones have a push service for that; Mobarchy has none. Until then the owner keeps
  the few that matter running. Mail, messages and calls are services, not apps: not affected.
- Windows sharing a unit (several web apps in one Chromium) freeze and thaw together.
- No switch for it on the phone yet (the file is edited, or the agent asked): a row per app in
  the settings is to come.
- Not measured yet on the phone: what it saves, and how apps take being frozen (sockets that
  time out, a page that reloads).

# 0052: Web Push, and pages that rest

- Status: accepted (2026-11-10)
- Date: 2026-11-10

## Context

Apps out of sight are frozen (ADR 0051), and a frozen app hears nothing. The owner wants the
notifications of his web apps all the same, and they are real Web Push: the app's server sends
to the browser engine's push service, which reaches the device over one connection the browser
process keeps, and the page's service worker shows the notification. The page needn't run for
that. The browser process must.

Bifrost granted pages the notification permission, but had the engine's push service off and
took none of the notifications pages asked to show.

## Decision

- **The push service is on** in the browser and in every web app (`isPushServiceEnabled`,
  QtWebEngine's: Chromium's, through Google's FCM), and **a page's notifications are the phone's**
  (`WebNotifier`: org.freedesktop.Notifications; a tap goes back to the page as a click).
- **A page out of sight rests instead of being frozen from outside:** after 10 s behind another
  app or tab, and silent, its lifecycle state is Frozen (scripts and drawing stop); in front
  again it goes on where it was. The process stays awake for the push service, so the
  shell's freezer leaves the browser and its web apps alone (`keep-running`).

Tried in the simulator against a push server of our own (VAPID): subscribed, pushed, shown as
the phone's notification; and pushed again with the page at rest.

## Not yet

- **Pushes while the phone sleeps.** The network doesn't wake it (ADR 0048), so a push waits
  for the next wake. The push connection would have to pass the Wi-Fi chip's filter and wake
  the phone, as Android's does.
- What a page at rest costs on the phone is not measured.
- Chromium's own web apps (it has the same push service): not looked at.

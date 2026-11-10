# 0053: The internet, known to work

- Status: accepted (2026-11-10)
- Date: 2026-11-10

## Context

Out of the house, on 5G, nothing got through; a hotspot from the phone didn't either. Flight
mode on and off brought it back. The logs: Wi-Fi was left at 09:08, mobile data was "up",
but its data call was the one set up 23 hours before, through a night's sleep and many cells.
It was dead at the network's end and oFono still called it active, so nothing set it up
again (why it died unannounced isn't known; oFono's binder plugin can't decode some of the
modem's indications, which may be how the news was lost). The same hole is on Wi-Fi: the
phone joins any network it knows, and Wi-Fi's route is before mobile's whether or not that
network has a way out.

Nothing on the phone tried whether the internet worked: "connected" was taken as "works".

## Decision

`mobarchy-connectivity` (os/rootfs/usr/lib/mobarchy/connectivity), as Android's
NetworkMonitor and data stall recovery:

- **Every link is tried through itself.** A link is an interface with a default route. A
  probe is bound to the interface (SO_BINDTODEVICE): a name looked up at the link's own name
  servers, a small page asked for that answers 204. That is "validated"; another answer is a
  "portal"; none (twice in a row) is "none". Two probe addresses run by different people
  (Cloudflare's and Google's `generate_204`; others in `/etc/mobarchy/connectivity.toml`,
  `probes = [...]`), so one of them being away isn't "no internet".
- **When:** as routes and addresses change (`ip monitor`), after a sleep and as the screen
  comes on, and with the screen on every minute for the link in use, every ten for the
  others. A link that didn't answer every 10 s. Nothing is probed with the screen off.
- **The validated link the routes prefer is used.** The routes themselves stay as networkd
  and mobarchy-mobile-data set them (Wi-Fi 600, mobile 1000). Only when the preferred link
  doesn't work and another does, a default route through the working one is put in front
  (metric 50) and the dead link's name servers are left out of systemd-resolved, until the
  preferred one works again. Nothing validated: the routes are left alone.
- **A dead mobile link is recovered in steps**, each given time to show (20, 40, 60 s): the
  data call taken down (mobarchy-mobile-data sets it up again), the packet network left and
  joined, the radio off and on: what the owner did by hand. The radio only when no other
  link works and no call is on (not known whether one is: as if). A ladder that didn't help
  is tried again after 5 min, then 10, up to 30.
- **The shell says what is so**: `/run/mobarchy/connectivity.json`; the status bar shows
  Wi-Fi that carries nothing with its own icon, the network's kind (5G) when the internet
  goes over mobile though Wi-Fi is connected, and "!" by mobile data that is up but dead.

## Consequences

- The probes tell two companies that a phone is on the net (an address, a user agent, no
  more), as every Android and Chrome does. They can be pointed elsewhere.
- A portal is known as such and gone around when mobile works; signing in to one is not
  made easier yet.
- A link is probed only with the screen on: what happens to a connection held through sleep
  (push, ADR 0052) is not this.
- Tried in the simulator (a dead link preferred by the routes: gone around in 10 s, and
  taken out again) and by unit tests of what it decides (`python3 -m pytest os/tests`). The
  recovery's steps against the modem and the status bar are not yet seen on the phone.

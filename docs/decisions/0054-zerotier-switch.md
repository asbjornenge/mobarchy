# 0054: ZeroTier has a switch, as an app from the store

- Status: accepted (2026-11-10)
- Date: 2026-11-10

## Context

The owner reaches his phone from his other machines over ZeroTier, and so does whoever
develops on it. It costs: its keepalives come every few seconds on every link the phone has,
and each one wakes a sleeping phone (ADR 0048 for Wi-Fi; over mobile data 60 packets in 4
minutes on 2026-11-10, the phone asleep 0 to 5 s at a time, ADR 0053). He asked for a way to
have it on when he needs it.

The first version was a tile in the shell's quick settings. Taken out the same day: ZeroTier
is one owner's use, and the shell is what every phone comes with.

## Decision

- **An app, `os/zerotier` (`mobarchy-zerotier`), in the store**: in Mobarchy's repository of
  packages, not in the image. One switch; on shows the network and its address.
- **Off is the service stopped and disabled**, so it stays off across a restart; on enables
  and starts it. Through one root helper, `/usr/lib/mobarchy-zerotier/helper status|on|off`,
  which the session may run without the PIN (the package's sudoers.d/zz-mobarchy-zerotier).
- **What is one owner's does not go into the shell.** An app to install is the place for it.

## Consequences

- With it off the phone is not reachable over ZeroTier, for development either: ssh over the
  local network, or the switch first.
- Joining a network is still `zerotier-cli join`, once: the app doesn't do that.
- Seen in the simulator with a stand-in unit (off, on, the service enabled and started). Not
  yet with ZeroTier itself on the phone.

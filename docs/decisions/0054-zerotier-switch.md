# 0054: ZeroTier has a switch

- Status: accepted (2026-11-10)
- Date: 2026-11-10

## Context

The owner reaches his phone from his other machines over ZeroTier, and so does whoever
develops on it. It costs: its keepalives come every few seconds on every link the phone has,
and each one wakes a sleeping phone (ADR 0048 for Wi-Fi; over mobile data 60 packets in 4
minutes on 2026-11-10, the phone asleep 0 to 5 s at a time, ADR 0053). He asked for a way to
have it on when he needs it.

## Decision

- **A tile in the quick settings**, there only where ZeroTier is installed (it is not in the
  image: the owner's own). On shows its network and address.
- **Off is the service stopped and disabled**, so it stays off across a restart; on enables
  and starts it. Through one root helper, `/usr/lib/mobarchy/zerotier status|on|off`, which
  the session may run without the PIN (sudoers.d/zz-mobarchy-zerotier), as the hotspot's.

## Consequences

- With it off the phone is not reachable over ZeroTier, for development either: ssh over the
  local network, or the switch first.
- Other networks of the kind (WireGuard, Tailscale) would want the same: one helper each, or
  this one made general, when there is a second.
- Seen in the simulator with a stand-in unit (the tile, on and off). On the phone the helper
  reads ZeroTier's state and network; the switch itself is not yet tried there.

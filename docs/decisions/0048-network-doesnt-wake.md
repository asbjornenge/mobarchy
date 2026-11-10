# 0048: The network doesn't wake a sleeping phone

- Status: accepted (2026-11-06)
- Date: 2026-11-06

## Context

The phone went from full to empty in 8 hours on 2026-11-05, with the screen off for most of
the last 5. It slept only 88 of those minutes: 2576 suspends, most ended by Wi-Fi within
seconds. Measured on 2026-11-06 (no USB, nothing connecting to it): 10 s asleep in 6 minutes,
at about 3 packets a second, nearly all of them ZeroTier, which comes as unicast UDP and so
passes ADR 0043's filter. Every packet holds the Wi-Fi driver's wake lock, so the phone hardly
gets to the suspend at all.

ZeroTier is a developer's cost, but any open connection is like it, and the chip can't tell a
keepalive from something that matters: the packets are encrypted.

## Decision

- **While it sleeps the chip passes only EAPOL** (Wi-Fi's group rekeying, so the link
  survives): a second APF program, `wifi-apf asleep`. Connections, ARP and IPv6's messages
  are dropped.
- **Only on the way to a suspend.** `suspend` installs it before it reads the wakeup count
  (that read waits for the driver's wake lock, and with packets coming it would wait for ever:
  the first version, after the read, slept 0 s in 10 minutes), keeps it through refused tries,
  and goes back to the screen-off filter when it wakes. With the screen on or an alarm ringing
  (no `sleep-ok`), with `stay-awake`, and in the seconds after a wake, the network works.
- **To wake it: the power key.** The owner's choice, over a wake packet on the local network or
  a connection to a server of one's own, either of which can come later.

## Consequences

- Calls, messages and alarms are not affected: the modem and the RTC wake the phone.
- Mail and other things from the network wait until it is awake. Nothing wakes it on a schedule
  yet; if that is missed, a short wake every so often is the next step.
- Spotify Connect can't start playback on a sleeping phone. Music already playing keeps it awake.
- It can't be reached over ssh or ZeroTier while asleep: press the key first (ZeroTier is back
  within seconds) and `touch /run/mobarchy/stay-awake`.
- **Tap to wake doesn't work in deep sleep, and it turns out it never did.** The touch
  controllers' interrupts (gpn banks, outside the SoC's always-on wakeup banks) don't wake the
  SoC: of 1639 resumes on 2026-11-05 none was from touch, and a tap on the sleeping phone on
  2026-11-06 did nothing for the minute before the key was pressed. It seemed to work because Wi-Fi
  woke the phone every few seconds, and the pending touch interrupt was handled then. Android does
  this in AoC (see `devices/comet/README.md`, Touch: tap to wake), which Mobarchy doesn't run.

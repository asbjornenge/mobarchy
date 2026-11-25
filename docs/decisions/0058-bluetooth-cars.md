# 0058: Bluetooth to a car

- Status: paired with a car; it connects by itself, music, next/previous and pause work
  (2026-11-25), but one connection had no music (Open); calls and contacts not yet
- Date: 2026-11-24

## Context

The phone could pair only with what it started pairing with itself, and only "just works":
it was never discoverable, the shell's agent refused other pairings and could not show a
code, the class of device said nothing of a phone, and WirePlumber's defaults announced a
speaker and a hands-free kit too.

## Decision

- **Visible while the Bluetooth page is in view** (BlueZ's own three minutes at most), and
  pairing from the other side only then. Elsewhere it is refused, as are services of devices
  that are not paired.
- **The agent is DisplayYesNo**: a code to compare (cars, computers) or to type (keyboards), on
  a card in the page; what the owner accepts is trusted, so it connects by itself later.
- **A smartphone** (`/etc/bluetooth/main.conf`, class 0x00020c). Not hostnamed's chassis: BlueZ
  makes "handset" a handheld computer.
- **The phone's roles only** (WirePlumber): A2DP and LE audio source, hands-free gateway.
- **The shell is the player** the device sees over AVRCP (`BluetoothPlayer`): the one in charge,
  always there. Play while something plays pauses: the car sent Play for every press of its
  pause button (seen in a trace), and did not ask for the player's state. (BlueZ's
  `mpris-proxy`, tried first, hands Play to the app, which plays already; and has a player per
  app.)

## Open

- **A connection without music** (2026-11-25, one of two that the car made by itself): BlueZ's
  own A2DP connect was refused as busy while the car connected, and Spotify's sound went to the
  hands-free link (PipeWire's transport `fd52`, its RFCOMM socket in a connection that worked),
  which failed: silence. In the one that worked the car set A2DP up within 2 s of hands-free and
  WirePlumber chose it. Busy was seen at the first pairing too, where music worked, so why A2DP
  was missing is not known yet.
- **Calls in the car.** The car has to be told of calls (a hands-free gateway over oFono, which
  is built without Bluetooth; PipeWire's own gateway knows no calls), and the call's audio has to
  go modem, AoC, Bluetooth controller. Pixel's audio HAL (ADR 0031) has the ports for that
  (`bluetooth-sco-car-kit`, `bluetooth-sco-headset-microphones`), but the controller's SCO goes
  over HCI here (for headsets' microphones) and would have to go to its PCM pins during a call.
- **Contacts and the call log in the car** (PBAP, obexd).

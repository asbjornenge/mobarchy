# 0058: Bluetooth to a car

- Status: pairing done (paired with a car 2026-11-24); music and its control to be confirmed;
  calls and contacts not yet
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
- **`mpris-proxy`** runs with the shell: players' tracks and controls over AVRCP.

## Open

- **Calls in the car.** The car has to be told of calls (a hands-free gateway over oFono, which
  is built without Bluetooth; PipeWire's own gateway knows no calls), and the call's audio has to
  go modem, AoC, Bluetooth controller. Pixel's audio HAL (ADR 0031) has the ports for that
  (`bluetooth-sco-car-kit`, `bluetooth-sco-headset-microphones`), but the controller's SCO goes
  over HCI here (for headsets' microphones) and would have to go to its PCM pins during a call.
- **Contacts and the call log in the car** (PBAP, obexd).

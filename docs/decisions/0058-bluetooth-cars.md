# 0058: Bluetooth to a car

- Status: paired; music, its controls, calls shown in the car, its contacts and
  call log (2026-12-04); the call's audio in the car not yet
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

## Calls in the car (2026-12-04)

- **oFono's hands-free gateway** (built with Bluetooth; its hands-free kit and dial-up plugins
  off, `ofono.service.d/bluetooth.conf`), PipeWire's backend set to oFono. The car shows a call
  and its number (answering and hanging up from the car not tried yet). (oFono registers the gateway only when it starts
  after PipeWire has let its own go: in that order.)
- **Contacts and the call log** (PBAP): BlueZ's obexd with its file-based phonebook,
  `~/phonebook/telecom` written by `phonebook-export` from the contacts and the call log
  (again when they change: `mobarchy-phonebook.path`); obexd offers the phonebook alone. A car
  that paired before it was there reads it after one more pairing. obexd 5.88's dummy
  phonebook crashes counting missed calls (a NULL callback into `foreach_vcard`): the missed
  ones are in `cch` only, marked MISSED, until obexd is fixed.
- **A Bluetooth device's microphone is not the phone's**: the car's had become the default
  source, Frigg's wake listener recorded from it, and WirePlumber switched the car to its call
  link for it, which plays nothing: silent music (likely the silent drive of 11-25 too).
  Bluetooth sources come below the phone's microphone, and there is no switch to the call
  link for a recording (`40-mobarchy-bluetooth.conf`).

## Open

- **A connection without music** (2026-11-25, one of two that the car made by itself): BlueZ's
  own A2DP connect was refused as busy while the car connected, and Spotify's sound went to the
  hands-free link (PipeWire's transport `fd52`, its RFCOMM socket in a connection that worked),
  which failed: silence. In the one that worked the car set A2DP up within 2 s of hands-free and
  WirePlumber chose it. Busy was seen at the first pairing too, where music worked, so why A2DP
  was missing is not known yet.
- **Calls in the car, the audio:** not yet. The car takes the call's audio link when told of a
  call (and "Transfer to Tesla" asks for it), but the audio goes modem, AoC, Bluetooth
  controller: Pixel's audio HAL accepts the car as a connected car kit
  (`connectExternalDevice` of `bluetooth-sco-car-kit`, with the car's address) and configures
  its port from its own suggestion (48 kHz), tried without a call. Still to do: the car's
  microphone the same way, the HAL's SCO mode (`IBluetooth.setScoConfig`), the controller's
  SCO to its PCM pins with the settings AoC expects (not known), and the link held during the
  call.

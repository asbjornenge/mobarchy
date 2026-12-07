# 0058: Bluetooth to a car

- Status: paired; music, its controls, calls shown in the car, its contacts and
  call log (2026-12-04); a call's audio on a Bluetooth device, with headphones and in the
  car (2026-12-05)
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

## A call's audio on a Bluetooth device (2026-12-05)

On a Pixel the call's audio reaches a Bluetooth device inside the hardware: Google's
Bluetooth HAL takes the SCO link's audio over HCI and passes it to AoC itself ("AOC
passthrough" in it), and AoC mixes it with the modem's. The phone runs BlueZ, so that path is
closed. Tried and dropped:

- the HAL's car-kit port (`connectExternalDevice` of `bluetooth-sco-car-kit`): accepted, but
  its audio goes to that passthrough;
- AoC's in-call PCMs opened from Linux beside the HAL's call (`audio_incall_cap_0`,
  `audio_incall_pb_0`): AoC crashed within a second (its microphone capture asserted on an
  empty mask, as in ADR 0031);
- the downlink to a "null" device: the HAL has none.

**The HAL's own in-call streams, as Android records a call and plays in-call music**:
`call-audio` (devices/comet) opens the mix ports `in-call-capture` (the telephony downlink is
routed to it, 48 kHz mono) and `in-call-playback` (routed to the telephony uplink, 48 kHz
stereo) with `IModule.openInputStream`/`openOutputStream`, patches telephony-rx to the one
and the other to telephony-tx instead of the earpiece and the microphone, and moves the audio
through the streams' fast message queues (shared memory, a futex to wake the HAL's worker;
the commands are raw 8-byte structs, the replies 56) each 10 ms. To and from PipeWire: the
device's hands-free sink and source (oFono's SCO link), `pw-play` and `pw-record`. The HAL
sets AoC up for that itself: no crash. The downlink is quiet from the capture (peaks near
-15 dBFS) and gets +12 dB.

- A device connected for calls (its card has the hands-free profile) takes the call from
  dialing on: its profile switched then, so the shell's ringback tone plays in it too. The
  Phone app and the lock screen's call screen have a Bluetooth button (the call to the phone
  and back); Speaker moves it to the phone's speaker. No proximity shade on Bluetooth.
- **Wideband (mSBC)**: PipeWire offers it to oFono only with `bluez5.enable-msbc`; oFono uses
  it when the device lists it (`AT+BAC=1,2`) and the kernel has transparent SCO. A codec chosen
  before stays until the device reconnects. Seen with headphones: `+BCS: 2`, 16 kHz.
- The device's sink and source at 100 % for the call: oFono's link hands PipeWire no volume,
  so the sink's own (the car's at 65 %, -11 dB) was a software one on top, and the car had to
  be at its maximum. The device's volume is the one for the call.
- The HAL makes its own earpiece and microphone patches on the telephony ports besides
  `call-audio`'s (a call on headphones played at the ear too): on a device, every patch
  between the telephony ports and the phone's speakers and microphones goes, and the HAL needs
  a device patch on the downlink to start the voice call in AoC (the in-call capture alone
  stayed silent), so the phone's routes come first and go once the device's are up.
- The call itself is narrowband over 2G (no VoLTE yet): the limit of its sound.

Learned on the way: the HAL refuses VOICE_CALL/VOICE_DOWNLINK as a mix port config's use case
(MIC is taken; the stream's metadata says VOICE_CALL); a null binder in a request parcelable
fails as BAD_TYPE (the output stream's callbacks are left out by the parcelable's size); a
`ParcelFileDescriptor` is not-null, 0, then the fd; `pw-record` gives its chunks, bigger than a
10 ms burst, all to be written each time (half was dropped once: choppy speech); each
direction in its own thread (one loop lost 40 % of the downlink while writing the uplink).

## Links through the phone's sleep (2026-12-07)

The car dropped every few seconds whenever the screen was off, and at its start fell back to
another phone: at each suspend the kernel's Bluetooth core drops every link and pauses page
scan (`hci_suspend_sync`, its PM notifier), and with no wakeup hook in the driver (H4 on a
UART) it does not wake for them (351 suspends in one drive, the link gone each time). Android
leaves the links to the controller, which wakes the host when the other end sends. Here too:

- `bt_keep_links` (devices/comet/kernel, an out-of-tree module, the GKI tree untouched): the
  controller's PM notifier taken out once it is up (as `HCI_QUIRK_NO_SUSPEND_NOTIFIER` does for
  a driver that asks).
- The bring-up (`/usr/lib/mobarchy/bluetooth`) sets up the wake lines as Pixel's own
  configuration does: nitrous' LPM (`/proc/bluetooth/sleep/lpm`: the host-wake interrupt, a
  wakeup source), the chip's sleep mode with HOST_WAKE (`firmware_config.json`'s
  `hci_setup_low_power_mode`), and the UART kept up through suspend (exynos_tty's
  `uart_dbg` 8, Pixel's `ApmUartSkipSuspend`). DEV_WAKE is held (`btwrite` 1): the kernel sends
  without asking for it, so the chip stays awake (Android lets it sleep between sends).

Seen in the car: connected with the screen off, music after.

## Open

- **A connection without music** (2026-11-25, one of two that the car made by itself): BlueZ's
  own A2DP connect was refused as busy while the car connected, and Spotify's sound went to the
  hands-free link (PipeWire's transport `fd52`, its RFCOMM socket in a connection that worked),
  which failed: silence. In the one that worked the car set A2DP up within 2 s of hands-free and
  WirePlumber chose it. Busy was seen at the first pairing too, where music worked, so why A2DP
  was missing is not known yet.
- **Calls in the car:** answering and hanging up from the car not tried yet.
- **The chip awake all the time** (DEV_WAKE held): letting it sleep needs DEV_WAKE raised before
  each send, which the kernel's H4 path does not do.

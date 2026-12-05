# 0031: Telephony — calls and SMS through ofono

- Status: in progress (branch): SMS in and out, calls in and out with audio; the
  microphone in a call and VoLTE still to check
- Date: 2026-10-16

## Context

The phone's SIM reader was a hardware fault until it was repaired (2026-10-16); telephony
was never built because there was nothing to talk to. Now the modem reads the SIM: ofono
(ofono-binder-plugin over the Android container's rild, ADR 0014) sees the SIM
(`SimManager`, carrier Talkmore), and exposes `VoiceCallManager`, `MessageManager`,
`NetworkRegistration` and `ConnectionManager` on `/ril_0`. What is missing is everything the
owner sees and uses: unlocking the SIM's PIN, showing the operator and signal, placing and
answering calls, and sending and reading SMS.

The owner's bar: "it MUST work before the phones are usable for anything beyond a toy."

## Decision

**A Phone app and a Messages app in the shell, over ofono on the system bus (`org.ofono`),
the same D-Bus-client pattern as Bluetooth (BlueZ).** ofono already does the hard part (the
modem, the RIL, the protocol); the shell is a client.

- **`Telephony` (`src/telephony.{h,cpp}`)**: one object, the active modem (`/ril_0`). It
  follows `org.ofono` with the ObjectManager/PropertiesChanged pattern and exposes to QML:
  - **SIM**: `simPresent`, `pinRequired` ("none"/"pin"/"puk"/…), `enterPin(pin)` /
    `resetPin(puk, newPin)` (`org.ofono.SimManager`). The lock screen shows the SIM-PIN
    prompt when `pinRequired` is "pin" (as it shows the owner's own PIN).
  - **Network**: `online` (`Modem.Online`, turned on once the SIM is unlocked),
    `operatorName`, `registration` ("registered"/"searching"/"denied"/…), `signal` (0–100)
    (`org.ofono.NetworkRegistration`).
  - **Calls** (`org.ofono.VoiceCallManager` and each `org.ofono.VoiceCall`): `calls`
    ([{path, state, number, name}]), `dial(number)`, `answer(path)`, `hangup(path)`,
    `hangupAll()`, `sendTones(dtmf)`. An incoming call raises the Phone app (or an
    in-call screen on the lock screen), like an alarm.
  - **SMS** (`org.ofono.MessageManager`): `sendMessage(to, text)`; incoming messages arrive
    on the `IncomingMessage` signal. Messages are kept by the shell in
    `~/.local/share/mobarchy/messages.json` (threads by number), the same file-owned pattern
    as the alarms (ADR 0028) and themes (ADR 0025), so the agent can read and write them too.
- **`qml/PhoneApp.qml`** (`mobarchy-shell --phone`, `org.mobarchy.Phone`): a dialer (keypad
  + recents), the registration/operator line, the in-call screen (mute, speaker, keypad,
  hang up), and the SIM-PIN prompt. **`qml/MessagesApp.qml`** (`--messages`,
  `org.mobarchy.Messages`): a conversation list and a thread view with a composer.
- **The agent** gets MCP tools (`mobarchy-mcp`): `call`, `hangup`, `sms_send`, `sms_list` —
  "ring mamma", "send en melding til …", and reading an SMS code aloud.
- **Incoming calls and messages** show as notifications and, for a call, a full-screen
  ringing screen that works over the lock screen (the alarm's pattern, ADR 0028); the power
  key silences the ringer.

## Call audio (comet)

Call audio is the device's: on comet it goes through AoC, the DSP that also plays music.
AoC starts call audio when its **voice endpoint** (PCM device 4, EP5,
"voice-call-downlink-0") is opened and prepared: the driver binds the modem to AoC ("Start
voice call", `Audio DSP State` "Telephony") and tells the modem the voice call is on;
closing it stops both. The switches alone (`Voice Call Mic Source`, the routes) do nothing
without it. `call-audio` (devices/comet, a user service beside the shell) follows oFono's
calls: from alerting to the end it holds the endpoint prepared (alsa-lib, nothing written:
AoC takes no samples, and a writer stalls and fails within seconds) and applies the
device's own mixer_paths.xml routes: "speaker-earpiece (VOICE)" (the top amp alone, the
earpiece) or "speaker (VOICE)" (both amps), "voice-call-downlink-0 -> speaker" and
"microphones -> voice-call-uplink-0". Every control it changes is read first and written
back after the call. It offers `org.mobarchy.CallAudio` on the session bus (`Speaker`,
`Muted`, `SetSpeaker`, `SetMuted`); the Phone app's Speaker and Mute buttons use it, and
show only on a device that has it.

## At the ear (2026-10-20)

During a call on the earpiece the shell claims the proximity sensor (ADR 0020); near, a
black layer covers the screen and takes the touches (`CallShade`), and the screen has no
timeout during a call. The display is not turned off: off, comet's touchscreen stops
reporting, and a cheek's touches were never released. The compositor then kept them down
after the call, and nothing but the Phone app took a tap until another call came.

## Through Pixel's audio HAL (2026-11-23)

People called heard themselves: an echo at the far end, on the earpiece too. Routed
directly, a call has none of the device's call tuning; the echo cancelling, the noise
suppression and the levels are Fortemedia's, which Pixel's audio HAL loads into AoC
(`/vendor/etc/aoc/*.dat` through `/dev/acd-audio_{input,output}_tuning`) when it starts a
call. So the container now runs that HAL (`android.hardware.audio.service-aidl.aoc`, from
comet.rc; its device nodes in device.toml), and `call-audio` asks it for the call as
Android's audio framework does, over binder (python-gbinder):

- from alerting or active on: `ITelephony.switchAudioMode` and `IModule.updateAudioMode`
  IN_CALL, `setTelecomConfig` (the voice volume), `setMicMute`, and two patches
  (`setAudioPatch`): the microphone to the telephony uplink, and the telephony downlink to
  the earpiece or the speaker (Speaker swaps that patch);
- at the end: the patches reset, the mode NORMAL.

Pixel's HAL starts the call in AoC itself ("Start voice call") and its routes are its own:
`call-audio` then touches no mixer control. The two together crashed AoC (its microphone
capture asserted on an empty microphone mask; the watchdog restarted it, ~20 s without
sound). Without the HAL (the container not up) the direct route above is the fallback.

The HAL's start waits for sensorservice, sensorservice for the sensor HAL, and the sensor
HAL for `IAudioExtension`, which the HAL registers only after its start: the stand-in from
`mobarchy-android-services` stays offered, and the HAL's takes the name over.

Pixel's HAL sets its mixer defaults when it starts and resets its routes' controls when a
call ends: the speaker amps off, their volume 0, no microphones, which are Linux's routes
too (music went silent after the first call). So `call-audio` reads Linux's route controls
(audio-up's paths) before the HAL's call and writes them back after it, and runs
`audio-up` again each time the HAL registers (python-gbinder's registration handler; the
container starting, the HAL restarting, or up already when `call-audio` starts).

The port config ids `call-audio` patches (`dumpsys` of `IModule/default`) are constants in
it, as comet's mixer paths were.

A call on a Bluetooth device (a car, headphones) goes through the HAL's in-call streams
instead of the earpiece and the microphone: ADR 0058.

## Open

- **The microphone in a call** is routed (EP4, the uplink) but not yet confirmed by someone
  on the other end.
- **VoLTE.** Calls fall back to 2G (circuit-switched); 4G/5G voice needs IMS, which the
  container does not run.
- **Mobile data** is not set up (`ConnectionManager` not attached; wifi only).
- Network registration took a while after the modem came up, but came by itself;
  `vendor.modem_ml_svc_sit` crash-looping in the container turned out not to matter for it.
- The SIM's "tries left" (`Retries`, a{sy}) is not read yet.

## Consequences

- Telephony is the shell's, over ofono; no Android dialer/UI is involved (the container runs
  only vendor services, no framework — ADR 0014).
- SIM-PIN handling lives with the lock screen's PIN (`pinlock`), so the two PIN prompts look
  and feel the same.

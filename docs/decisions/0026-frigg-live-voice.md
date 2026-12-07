# 0026: Frigg: a live voice conversation with the agent

- Status: accepted (phase 1 built; phases 2 and 3 to come)
- Date: 2026-10-07

## Context

The owner wants to talk to the phone the way they talk to the Claude and ChatGPT apps'
voice modes: speak, hear the answer as it is being made, and interrupt it. Later it should
also wake on a phrase. The phone's name is Frigg. Norwegian and English are a must, other
languages are welcome. Local speech comes first; the owner will add a cloud key for
smoothness and speed.

Already there: dictation (whisper.cpp with NB-Whisper on the phone, ADR 0006), and the
agent with the phone's tools, the web and the owner's connectors (ADR 0010).

## Decision

**A live conversation is `mobarchy-agent talk`.** It is a process, like the agent's runs, with
JSON events out (state, heard, said, error) and commands in (stop, interrupt). The shell
starts it and shows it. A turn goes:

1. **Listen.** From the microphone. The owner can talk over Frigg when she can't hear
   herself: in Bluetooth earphones (or with an echo canceller, if a device has one that
   works). From a loudspeaker a tap on the orb interrupts her. (PipeWire's WebRTC echo
   canceller wanted 10 ms quanta; on comet that made the speaker underrun and crackle, so it
   is not used.)
   Silero VAD (onnxruntime) finds where speech begins and ends: about 0.7 s of silence
   ends a turn.
2. **Understand.** Local: whisper.cpp, in the language the owner speaks: the system's
   (`LANG`), or `MOBARCHY_TALK_LANGUAGE` (e.g. `no`, `en`). English is the default.
   - Norwegian: NB-Whisper with the language set, ~1.5–2 s on comet. OpenAI's multilingual
     model writes poor Norwegian, and NB-Whisper can't do other languages: it writes
     Norwegian whatever is spoken, and with detection it looped on a phrase.
   - Other languages: OpenAI's multilingual small with the language set, ~1.3 s on comet.
   - `auto` detects the language with the multilingual model, but takes ~7 s on comet.
   - Cloud, with a key: OpenAI's transcription, every language and fast.
   - **With an ElevenLabs key, the default since 2026-10-12: Scribe v2 Realtime**
     (`scribe.py`). A turn is streamed while it is said (a WebSocket from the start of
     speech, committed at its end by Frigg's own VAD), so its text is there ~0.35–0.4 s
     after the owner stops. Measured on comet with the same 6.5 s of Norwegian: NB-Whisper
     small took 9 s and misheard; Scribe 0.38 s, and right. Names it wouldn't know are
     given as keyterms (Frigg, Mobarchy, Bifrost; `MOBARCHY_TALK_KEYTERMS` adds more). No
     network or a refusal: whisper on the phone with the same audio. The wake phrase
     stays on the phone: the sound goes out only during a conversation.
3. **Think.** Frigg goes on in the Mobarchy chat's Claude Code session (`--resume`), and
   leaves the chat its session afterwards: what is said to one, the other knows. If the chat
   moved on while Frigg waited, Frigg resumes it again before the next turn. The session
   stays open for the whole conversation, on Sonnet unless the owner chooses another for
   Frigg in the chat's menu (Opus, Sonnet, Haiku; `mobarchy-agent model frigg`, or
   `MOBARCHY_TALK_MODEL`; the chat's own model is chosen there too). On comet Sonnet's
   first words come after ~1–3 s, the default
   model's after 5–7
   (`--input-format stream-json`, `--include-partial-messages`). The first answer comes
   without a cold start for every turn. It has the agent's tools and rules (ADR 0010,
   0024), plus a voice brief: short spoken sentences, no markdown, the owner's language,
   and before any tool a short sentence of what it is about to do. **Never silence:** if
   it starts on a tool without having said anything, or has said nothing 2.5 s after the
   owner stopped, Frigg says a line of her own ("Jeg søker litt på nettet.", "Et
   øyeblikk."). What it said before a tool is spoken at once, not held for more text.
   Each turn's timing (heard, first words, first tool, first sound) goes to the journal.
4. **Speak** each sentence as soon as it is complete, while the rest is still coming.
   Local: Piper, with a voice for the language heard. A service: ElevenLabs or OpenAI,
   streamed, every language.
5. **Interrupt.** Speech while Frigg talks (where it can, see 1) stops the voice at once, and the owner's words
   become the next turn.

Each turn is also written to the agent's conversation, so it is in the home screen's
history.

**Local first, services as a choice.** `~/.config/mobarchy/agent.env`, each with its key:
- `MOBARCHY_TALK_STT`: `elevenlabs` (Scribe; the default with `ELEVENLABS_API_KEY`),
  `whisper` (the phone; the default without) or `openai` (`OPENAI_API_KEY`).
- `MOBARCHY_TALK_TTS`: `piper` (default, the phone), `elevenlabs` (`ELEVENLABS_API_KEY`) or
  `openai`. ElevenLabs' Flash streams a sentence's sound as it is made: the first of it
  reaches comet ~0.25–0.35 s after the request, against Piper's 0.4 s for a whole sentence,
  and it sounds human, in Norwegian too. (`eleven_v4_turbo`, tried 2026-10-12, sounds
  livelier but its first sound came after 0.5–0.8 s; `MOBARCHY_TALK_TTS_MODEL` chooses.)
- `MOBARCHY_TALK_VOICE` (the service's voice: an ElevenLabs voice id, an OpenAI voice name),
  `MOBARCHY_TALK_SPEED`, `MOBARCHY_TALK_LANGUAGE`, `MOBARCHY_TALK_MODEL`.
- Without a key everything works on the phone. It is slower, and the voice sounds less
  natural. A choice without its key falls back to the phone.

**Models by language.** The first conversation in a language downloads what it needs:
whisper's model for it (NB-Whisper for Norwegian, the multilingual one for the rest) and a
Piper voice from Piper's catalogue (ours for Norwegian and English; else one speaker, at
the best quality). The overlay shows the download. English's voice is always there, for a
language Piper has no voice for.
- Without a key everything works on the phone. It is slower, and the voice sounds less
  natural.

**Phases**
1. A live conversation from a button (now).
2. The wake phrase "Hei Frigg": openWakeWord's small ONNX models on the CPU, trained for the
   phrase with synthetic speech. Nothing leaves the phone before it is heard. It has a
   switch (always, while charging, off), because the microphone stays on.
3. Battery, the lock screen (Frigg answers there; what needs the phone unlocked asks for
   it, as today), and more languages.

Measured on comet, one turn spoken as "Hva blir været i Oslo i morgen?": heard after 0.9 s;
the first sentence ("Jeg sjekker værmeldingen for Oslo") after 5.1 s, during the web search;
the forecast after 10.8–12.1 s. Piper takes 0.4 s a sentence, and Silero 0.1 ms a window.

**The wake phrase (phase 2).** `mobarchy-agent talk --wake` waits for "Hei Frigg"
("waiting"), then talks as from the button: the words after the phrase are the first turn.
After 8 s without speech it waits again; Claude Code's session stays open for 10 minutes of
waiting. The shell runs it while the owner's switch says so
(the overlay's "Hei Frigg": always, while charging, off; `~/.config/mobarchy/frigg.ini`). The status bar shows a microphone while it listens.

- Detection is openWakeWord's pipeline, run with onnxruntime alone (`wake.py`; the same
  scores as openWakeWord's own code): ~16 % of one core on comet.
- The classifier is ours, trained by `agent/wakeword/train` on synthetic speech: the English
  generator's 904 speakers, Nordic Piper voices, and ElevenLabs' Norwegian voices; with
  Norwegian speech (FLEURS) among the negatives, since the owner speaks Norwegian all day.
- A soft chime says Frigg is listening.
- The classifier, from synthetic voices, missed most of the owner's own "Hei Frigg". Learning
  the voice now also asks for the phrase 6 times; the phone trains a logistic regression on
  those windows against the owner's other sentences (openWakeWord's custom verifier, in
  numpy, a few seconds). It scored the owner's real phrase 0.95–1.0 where the classifier
  gave 0.001, so it wakes Frigg by itself at 0.9 twice in a row (80 ms apart). The
  threshold is 0.3 (`MOBARCHY_TALK_WAKE_THRESHOLD`): still no false wakes in 12 h.

**A locked phone (phase 3): Voice Match.** "Hei Frigg" works on a locked phone too. Who
speaks decides what Frigg may do:
- The owner's voice: as on an unlocked phone (the chat's session, everything). What needs
  approval (installing, sudo) still needs the phone unlocked, with a fingerprint or the PIN:
  the tool says so, and Frigg asks the owner to unlock and tries again.
- Another voice: a Claude Code of its own (its own configuration with the owner's login only:
  none of their memory, history or connectors; `--strict-mcp-config`), the web, and the phone's
  harmless tools, which mobarchy-mcp enforces (`?voice=guest`: battery, time, music, ...).
  It doesn't see or write the owner's conversation, and starts afresh for the next guest.
- A phone without a PIN keeps no one out anyway: everyone is the owner.

Voice Match is NVIDIA NeMo's TitaNet small speaker embedding (onnxruntime, NeMo's features in
numpy: `speaker.py`), against the mean of 8 sentences the owner reads once ("Learn my voice"
in the overlay; `talk --enroll`). Of four models tried on 22 Norwegian voices (12 ElevenLabs,
10 Piper; `agent/wakeword/voicematch.py`), it separated them best: at a cosine of 0.6, 0.1 %
of other voices' sentences get in, and 1 % of the owner's are refused. CAM++ let in 70 %.
A check takes ~60 ms on comet. It can be fooled by a recording of the owner, so it opens the
owner's data, never approvals.

## Live with an ElevenLabs agent (2026-12-01)

The owner used Frigg little: "lots of mistakes, and the dialogue stutters; it has to be more
live". Each turn went through Claude Code with all its tools (seconds before the first word),
a turn ended on a fixed 0.7 s of silence, the voice came a sentence at a time, and from the
loudspeaker she couldn't be interrupted (no echo canceller).

So a conversation started from the screen is now an **ElevenLabs agent**'s (their Agents
Platform), set up in the owner's account by `mobarchy-agent live setup` from what is in
`mobarchy_agent/live.py` (its prompt, Claude Sonnet 5.5 as its model, the owner's voice and
language from agent.env); its id is kept in `~/.config/mobarchy/frigg-elevenlabs.json`:

- **The conversation is theirs**: recognition, their turn-taking model, interruptions, the
  voice. It runs in the shell, in Qt WebEngine (`FriggLive.qml`, `data/frigg-live`: their
  JavaScript client, 1.38.0, vendored), over WebRTC: **Chromium's echo canceller** is in that
  path, and the owner can talk over her from the loudspeaker. (PipeWire's had crackled.)
- **What needs the phone** (its data, the web, acting on it) is one client tool, `phone`: the
  request goes to the phone's agent (`mobarchy-agent --json`, the chat's conversation, as
  before), and the answer back to the conversation, which says it.
- The page asks the shell for a conversation's token (`mobarchy-agent live token`): the key
  stays in agent.env, out of the page.
- `Talk` stays what the screen shows (state, heard, said, doing); the page tells it.
- The wake phrase and the lock screen keep her own engine for now (Voice Match decides there
  who may do what); "Hei Frigg" waits again after a live conversation.
- Chromium's sound needed bigger buffers on comet's speaker, as Android's and Spotify's
  (`pipewire-pulse.conf.d/50-mobarchy-chromium.conf`): it crackled.

Tried on comet with a trial page in Bifrost first: "it works quite well: she hears better,
it's more natural, I can interrupt her better", and she used the calendar through `phone`.
The cost is ElevenLabs' agent minutes (the plan's; not known here).

In the car (2026-12-06): her own words came back from its speakers through the phone's
microphone as the owner's (the transcripts showed them), and each stopped her; the browser's
echo cancelling does not take away a Bluetooth device's sound. With the sound in the room
from a Bluetooth device that is not headphones (the output's form factor: car, speaker), the
page mutes the microphone while she speaks, and opens it 0.7 s after (the device plays late);
a tap on her opens it at once (`Talk.liveInterrupt`). Used in the car: not stopped by it.
Silent, not muted (2026-12-07): the SDK's mute stops the track, and with it stopped and
started each turn her answers came after ~7 s of "silence" instead of ~1-2 (ElevenLabs' turn
metrics). The microphone goes through a gain the page sets to 0 or 1 (getUserMedia wrapped).

Louder (2026-12-07): her voice came out at peaks near -7 dBFS, ~8 dB under music, through an
`<audio>` element whose volume stops at 1. Her stream goes through a compressor and a gain of
2.2 instead (the element plays silently, as the stream needs it to), routed anew for each new
stream or track (once only, she was silent from the second conversation on).

A new conversation (+) ends a live one and gives the next none of what was said before: the
page kept the context it had fetched ahead, and "remember Albin" was remembered across +.

## Consequences

- Frigg is the agent with a voice, not a separate assistant: the same tools, permissions
  and history.
- Phase 1 needs the Claude agent; the others answer through their one-shot runs, more
  slowly.
- Without an echo canceller, talking over Frigg from the loudspeaker isn't possible, and
  music playing confuses her: she should pause it while listening.
- Local speech costs CPU: whisper's few seconds per turn and Piper's synthesis are the
  latency without a key.

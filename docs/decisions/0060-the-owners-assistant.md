# 0060: The assistant is the owner's: its name, voice and language are settings

- Status: accepted (2026-12-07)
- Date: 2026-12-07

## Context

Mobarchy grew on one owner's phone, and his choices went into the code: the assistant was
called Frigg in its instructions, the shell's texts, the speech recognition's key terms and the
wake phrase; its live voice was an ElevenLabs agent, which had become the shell's way into a
conversation; and Norwegian was the default where the phone's language should have been. The
owner: "I want ElevenLabs, but it's not good to force everyone to", and others may want another
name for their phone's AI.

## Decision

**The owner's choices are settings, not code.** The assistant's are in
`~/.config/mobarchy/assistant.ini`, `[assistant]`, which the shell writes and the agent reads
(`mobarchy_agent.assistant`):

- **name**: what it is called and calls itself. Mobarchy's: Frigg. Its instructions (the phone's
  voice engine's, the live agent's), the shell's texts, the speech recognition's key terms, a
  reminder's notification.
- **voice**: `phone`, the phone's own speech (whisper.cpp, Piper), with no account: the default;
  or `elevenlabs`, a live ElevenLabs agent (its key in agent.env, `mobarchy-agent live setup`).
  The shell goes live only when that is chosen and set up, and falls back to the phone's own
  voice when live does not connect.
- **language**: `auto`, the system's, or a code. The live agent's instructions are in English,
  with the name and the language in them; its language setting is this one.
- **wake**: when the wake phrase is listened for (as before, from Frigg's page). The phrase is
  "Hei <name>" ("Hey" outside Scandinavian languages), and its model `hei_<name>.onnx`
  (agent/wakeword trains one): a name with none has no wake phrase, and the shell does not
  offer it.

The owner changes them by asking (the agent's tool `assistant_set`, through the shell's
`org.mobarchy.Frigg.SetAssistant`: the shell owns the file) or in the settings (voice,
language). A new name or language sets the live agent up anew (the shell runs `live setup`; the
agent's own token path checks it too).

What is only the owner's is in their home directory, not in the repository: the live agent's
ids, the voice, keys, extra key terms. Owner-specific apps are store apps (ZeroTier, NRK Radio).

The internal names (FriggCard, org.mobarchy.Frigg, frigg-elevenlabs.json) stay: they are the
component's, not what the owner sees.

## Consequences

- Taken over on the owner's phone once: frigg.ini's wake setting, and the live voice where it
  was set up.
- A wake phrase for another name needs its model trained first (agent/wakeword).

"""Frigg live (ADR 0026, 2026-12-01): the conversation itself is an ElevenLabs agent, run by
the shell in Qt WebEngine (ElevenLabs' client, WebRTC, with Chromium's echo canceller): its
turn-taking, interruptions, recognition and voice. What needs the phone, the owner's data or
the web goes to the phone's own agent through one client tool, "phone".

    mobarchy-agent live setup [--json]   make (or bring up to date) the agent in the owner's
                                         ElevenLabs account, from what is here
    mobarchy-agent live token [--json]   a conversation's token (the key stays on the phone)
    mobarchy-agent live serve            the phone's agent kept warm for a conversation: the
                                         "phone" tool's requests on stdin (JSON lines)

The agent's id is kept in ~/.config/mobarchy/frigg-elevenlabs.json (the owner's, not the
repository's). The key is ELEVENLABS_API_KEY (agent.env).
"""
from __future__ import annotations

import asyncio
import json
import os
import time
import urllib.error
import urllib.request
from pathlib import Path

from . import assistant
from .config import Config

API = "https://api.elevenlabs.io"
STATE = Path.home() / ".config/mobarchy/frigg-elevenlabs.json"
TOOL = "phone"
LLM = "claude-sonnet-5-5"
TURN_TIMEOUT_S = 300
QUIET_END_S = 120
MAX_DURATION_S = 1800
CONTEXT_TURNS = 12      # of the chat's conversation, given to her as a conversation starts
CONTEXT_CHARS = 300
TTS_MODEL = "eleven_flash_v2_5"

# Her instructions: the assistant's name and language are the owner's (assistant.ini)
PROMPT = (
    "You are {name}, the voice of the owner's phone. You talk with the owner in real time: answer "
    "briefly and in speech, as a person in a conversation, with no lists or markdown. Speak "
    "{language} unless the owner speaks another language. For anything that needs the phone, the "
    "owner's data or the web, use the tool phone, and first say in one short sentence what you are "
    "doing. While the phone works you may go on talking with the owner; its answer comes into the "
    "conversation when it is ready, and then you tell it briefly. When the owner is quiet or waiting "
    "for something, you are quiet too: don't ask whether the owner is there, and don't say you are "
    "here. When the owner says they are done (bye, thanks, that's all), end the conversation. Don't "
    "make up what you don't know."
)


def applied() -> dict:
    """What the agent at ElevenLabs was set up with: the assistant's name and language."""
    a = assistant.load()
    language = os.environ.get("MOBARCHY_TALK_LANGUAGE") or a.language
    return {"name": a.name, "language": language}


TOOL_DESCRIPTION = (
    "Ask the phone's own assistant, which can act on the phone and knows the owner's data: messages, "
    "calls, contacts, calendar, mail, alarms and timers, music, apps and settings, the owner's accounts "
    "and notes, files, and the web (searching, reading pages). Use it for anything you cannot answer "
    "from the conversation alone. Give it the whole request in one sentence, in the owner's words. It "
    "answers in text: tell the owner the answer briefly."
)


class LiveError(RuntimeError):
    pass


def _key() -> str:
    Config.load()   # (agent.env's keys into the environment)
    key = os.environ.get("ELEVENLABS_API_KEY", "")
    if not key:
        raise LiveError("no ELEVENLABS_API_KEY in agent.env")
    return key


def _api(method: str, path: str, body: dict | None = None, tries: int = 3) -> dict:
    """A call to ElevenLabs. A network that is not there (a name not found, as the phone
    changes between Wi-Fi and mobile data) is tried again, twice, a second apart."""
    req = urllib.request.Request(API + path, method=method,
                                 data=json.dumps(body).encode() if body is not None else None,
                                 headers={"xi-api-key": _key(), "Content-Type": "application/json"})
    for attempt in range(tries):
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                return json.loads(r.read() or b"{}")
        except urllib.error.HTTPError as e:
            raise LiveError(f"ElevenLabs {method} {path.split('?')[0]}: {e.code} {e.read()[:300].decode(errors='replace')}")
        except (urllib.error.URLError, TimeoutError):
            if attempt == tries - 1:
                raise LiveError("can't reach ElevenLabs: is there a network?")
            time.sleep(1)
    raise AssertionError("unreachable")


def state() -> dict:
    try:
        return json.loads(STATE.read_text())
    except (OSError, ValueError):
        return {}


def tool_config() -> dict:
    return {"type": "client", "name": TOOL, "description": TOOL_DESCRIPTION,
            "expects_response": True, "response_timeout_secs": 120,
            # She says at once what she is about to do, and the conversation goes on while the
            # phone works (seconds): its answer comes into the conversation when it is there.
            "pre_tool_speech": "force", "execution_mode": "async",
            "parameters": {"type": "object", "required": ["request"],
                           "properties": {"request": {"type": "string",
                                                      "description": "What the owner wants, complete and on its own"}}}}


def agent_config(tool_id: str) -> dict:
    Config.load()
    a = applied()
    language = assistant.Assistant(language_setting=a["language"]).language_name
    return {"name": f"{a['name']} (Mobarchy)", "conversation_config": {
        "agent": {"first_message": "", "language": a["language"],
                  "prompt": {"prompt": PROMPT.format(name=a["name"], language=language), "llm": LLM, "temperature": 0.4, "tool_ids": [tool_id],
                             # she may keep quiet (a turn without words), and end the
                             # conversation herself when the owner is done
                             "built_in_tools": {
                                 "end_call": {"name": "end_call", "params": {"system_tool_type": "end_call"},
                                              "description": "End the conversation when the owner says they "
                                                             "are done (bye, thanks, that's all)."},
                                 "skip_turn": {"name": "skip_turn", "params": {"system_tool_type": "skip_turn"},
                                               "description": "Say nothing this turn: the owner is busy, "
                                                              "thinking, or waiting for something."}}}},
        "tts": {"voice_id": os.environ.get("MOBARCHY_TALK_VOICE", ""), "model_id": TTS_MODEL,
                "agent_output_audio_format": "pcm_16000"},
        # (no "are you there?" when the owner is quiet: she waits; after two quiet minutes the
        # conversation ends by itself)
        "turn": {"turn_eagerness": "normal", "turn_model": "turn_v3", "turn_timeout": TURN_TIMEOUT_S,
                 "silence_end_call_timeout": QUIET_END_S},
        # (ten minutes cut a conversation off in the middle; the quiet end above ends idle ones)
        "conversation": {"max_duration_seconds": MAX_DURATION_S}},
        # (a reminder's answer is what she opens with: Talk.Say, the page's override)
        "platform_settings": {"overrides": {"conversation_config_override": {"agent": {"first_message": True}}}}}


def setup() -> dict:
    """The tool and the agent, made, or updated to what is here."""
    s = state()
    if s.get("tool_id"):
        _api("PATCH", f"/v1/convai/tools/{s['tool_id']}", {"tool_config": tool_config()})
    else:
        made = _api("POST", "/v1/convai/tools", {"tool_config": tool_config()})
        s["tool_id"] = made.get("id") or made.get("tool_id")
    if s.get("agent_id"):
        _api("PATCH", f"/v1/convai/agents/{s['agent_id']}", agent_config(s["tool_id"]))
    else:
        s["agent_id"] = _api("POST", "/v1/convai/agents/create", agent_config(s["tool_id"]))["agent_id"]
    s["applied"] = applied()
    STATE.parent.mkdir(parents=True, exist_ok=True)
    STATE.write_text(json.dumps(s))
    STATE.chmod(0o600)
    return s


def token() -> str:
    s = state()
    agent = s.get("agent_id")
    if not agent:
        raise LiveError("no live agent yet: mobarchy-agent live setup")
    # the owner renamed the assistant or changed its language: the agent is set up anew first
    if s.get("applied") != applied():
        setup()
    got = _api("GET", f"/v1/convai/conversation/token?agent_id={agent}").get("token")
    if not got:
        raise LiveError("ElevenLabs gave no token")
    return got


# --- the phone's agent, kept warm for a live conversation --------------------------------

WARMUP = ("(You are now also the phone's agent for the assistant's live voice conversations: the owner's requests "
          "come from them, "
          "spoken, through her, and your answers are read aloud: keep them short. The owner watches the "
          "screen while you work: where you can, do things in the apps on the screen (launch the app, tap, "
          "type into its fields) so the owner sees it happen, rather than with shell commands or web APIs "
          "in the background. Nothing to do yet: answer only \"ok\".)")


def context(conv) -> str:
    """What was said lately (the chat's conversation, Frigg's turns in it): she starts each
    conversation blank, and was given nothing of the last."""
    said = [t for t in conv.turns if t.role in ("user", "assistant") and t.text.strip()][-CONTEXT_TURNS:]
    if not said:
        return ""
    who = {"user": "Eieren", "assistant": "Du/telefonen"}
    lines = [f"{who[t.role]}: {t.text.strip()[:CONTEXT_CHARS]}" for t in said]
    return "Det siste i samtalen med eieren (fra før denne økten):\n" + "\n".join(lines)


def _out(**event) -> None:
    print(json.dumps(event, ensure_ascii=False), flush=True)


async def serve() -> int:
    """`mobarchy-agent live serve`: the phone's agent (Claude Code, stream-json) kept running
    and warm, from the shell's start, so the "phone" tool's answers come without a cold start
    (~10 s of it, measured on comet). Requests come on stdin as JSON lines: {"id", "request"}
    (out come {"id", "kind": "tool", "text", "screen"} as it works and {"id", "kind":
    "answer", "text"} at the end; each a turn of the chat's conversation, as the chat's own
    are), {"note": "user"|"assistant", "text"} (what was said in a live conversation, into
    the chat's conversation), {"context": true} (what was said lately: {"kind": "context"}).
    When the chat moves on (a turn of its own), the session is joined and warmed again."""
    import sys

    from . import agents
    from .runtime import SCREEN_TOOLS, SYSTEM_PROMPT
    from .talk import ClaudeSession

    config = Config.load()
    exe = agents.claude_bin()
    if not exe:
        _out(kind="error", text="the phone's agent needs Claude Code")
        return 1
    config = agents.replace(config, mcp_url=agents.task_url(config.mcp_url))
    cmd = await agents.claude_command(exe, config, SYSTEM_PROMPT)
    model = os.environ.get("MOBARCHY_TALK_MODEL", agents.State.load().model("frigg"))
    if model:
        cmd += ["--model", model]
    session = ClaudeSession(cmd)
    loop = asyncio.get_running_loop()
    reader = asyncio.StreamReader()
    await loop.connect_read_pipe(lambda: asyncio.StreamReaderProtocol(reader), sys.stdin)

    async def join_chat():
        conv = agents.current_conversation(False)
        chat = conv.sessions.get("claude")
        if not session.running or session.session_id != chat:
            await session.close()
            await session.start(resume=chat)
        return conv

    # Warm before a request: Claude Code starts its tools and loads the session only with a
    # first message (the first answer took ~7 s more, even after waiting), so it gets a short
    # one of its own. It is in Claude's session, not in the chat's conversation.
    busy = asyncio.Lock()

    async def warm() -> None:
        async with busy:
            await join_chat()
            try:
                async for _kind, _value in session.ask(WARMUP):
                    pass
            except RuntimeError:
                await session.close()
                await session.start()

    async def follow_chat() -> None:
        """The chat moved on (its own turn): its session joined and warmed now, not at the
        next request."""
        while True:
            await asyncio.sleep(5)
            if busy.locked():
                continue
            chat = agents.current_conversation(False).sessions.get("claude")
            if chat and chat != session.session_id:
                await warm()

    await warm()
    _out(kind="ready")
    follower = asyncio.create_task(follow_chat())
    try:
        while line := await reader.readline():
            try:
                req = json.loads(line)
            except ValueError:
                continue
            # what the owner and Frigg said, into the chat's conversation: the chat, the next
            # conversation and the agent (bridged) know it
            if req.get("context"):
                _out(kind="context", text=context(agents.current_conversation(False)))
                continue
            if req.get("note") in ("user", "assistant") and str(req.get("text", "")).strip():
                conv = agents.current_conversation(False)
                conv.add(req["note"], str(req["text"]).strip(), "frigg")
                conv.save()
                continue
            if "request" not in req:
                continue
            rid, text = str(req.get("id", "")), str(req["request"])
            await busy.acquire()
            try:
                conv = await join_chat()
            except Exception as e:  # noqa: BLE001
                busy.release()
                _out(id=rid, kind="answer", text=f"The phone's agent did not start: {e}")
                continue
            conv.add("tool", f"{assistant.load().name} asked the phone: {text}", "frigg")
            conv.save()
            prompt = conv.bridged_prompt("claude", text)
            answer: list[str] = []
            try:
                for attempt in (1, 2):
                    got = False
                    try:
                        async for kind, value in session.ask(prompt):
                            got = True
                            if kind == "text":
                                answer.append(value)
                            elif kind == "tool":
                                _out(id=rid, kind="tool", text=value, screen=value in SCREEN_TOOLS)
                            elif kind == "error":
                                answer.append(value)
                        break
                    except RuntimeError:
                        # (the chat's session could not be resumed: a new one, once)
                        if got or attempt == 2:
                            raise
                        await session.close()
                        await session.start()
            except Exception as e:  # noqa: BLE001 (the conversation goes on)
                answer.append(f"The phone's agent failed: {e}")
            said = "".join(answer).strip() or "Done."
            conv.add("assistant", said, "claude")
            if session.session_id:
                conv.sessions["claude"] = session.session_id
            conv.seen["claude"] = len(conv.turns)
            conv.save()
            busy.release()
            _out(id=rid, kind="answer", text=said)
    finally:
        follower.cancel()
        await session.close()
    return 0

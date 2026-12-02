"""Frigg live (ADR 0026, 2026-12-01): the conversation itself is an ElevenLabs agent, run by
the shell in Qt WebEngine (ElevenLabs' client, WebRTC, with Chromium's echo canceller): its
turn-taking, interruptions, recognition and voice. What needs the phone, the owner's data or
the web goes to the phone's own agent through one client tool, "phone".

    mobarchy-agent live setup [--json]   make (or bring up to date) the agent in the owner's
                                         ElevenLabs account, from what is here
    mobarchy-agent live token [--json]   a conversation's token (the key stays on the phone)

The agent's id is kept in ~/.config/mobarchy/frigg-elevenlabs.json (the owner's, not the
repository's). The key is ELEVENLABS_API_KEY (agent.env).
"""
from __future__ import annotations

import json
import os
import time
import urllib.error
import urllib.request
from pathlib import Path

from .config import Config

API = "https://api.elevenlabs.io"
STATE = Path.home() / ".config/mobarchy/frigg-elevenlabs.json"
NAME = "Frigg (Mobarchy)"
TOOL = "phone"
LLM = "claude-sonnet-5-5"
TTS_MODEL = "eleven_flash_v2_5"

PROMPT = (
    "Du er Frigg, stemmen til eierens telefon. Du snakker med eieren i sanntid: svar kort og "
    "muntlig, som en person i en samtale, uten lister eller markdown. Snakk norsk (bokmål) med "
    "mindre eieren snakker et annet språk. For alt som trenger telefonen, eierens data eller nettet, "
    "bruk verktøyet phone, og si først en kort setning om hva du gjør. Ikke dikt opp ting du ikke vet."
)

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
                raise LiveError("Frigg can't reach ElevenLabs: is there a network?")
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
            "parameters": {"type": "object", "required": ["request"],
                           "properties": {"request": {"type": "string",
                                                      "description": "What the owner wants, complete and on its own"}}}}


def agent_config(tool_id: str) -> dict:
    Config.load()
    return {"name": NAME, "conversation_config": {
        "agent": {"first_message": "", "language": os.environ.get("MOBARCHY_TALK_LANGUAGE", "no") or "no",
                  "prompt": {"prompt": PROMPT, "llm": LLM, "temperature": 0.4, "tool_ids": [tool_id]}},
        "tts": {"voice_id": os.environ.get("MOBARCHY_TALK_VOICE", ""), "model_id": TTS_MODEL,
                "agent_output_audio_format": "pcm_16000"},
        "turn": {"turn_eagerness": "normal", "turn_model": "turn_v3"}}}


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
    STATE.parent.mkdir(parents=True, exist_ok=True)
    STATE.write_text(json.dumps(s))
    STATE.chmod(0o600)
    return s


def token() -> str:
    agent = state().get("agent_id")
    if not agent:
        raise LiveError("no Frigg agent yet: mobarchy-agent live setup")
    got = _api("GET", f"/v1/convai/conversation/token?agent_id={agent}").get("token")
    if not got:
        raise LiveError("ElevenLabs gave no token")
    return got

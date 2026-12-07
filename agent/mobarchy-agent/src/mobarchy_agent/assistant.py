"""The phone's assistant, as its owner wants it (ADR 0060): its name, its voice engine, its
language and its wake phrase are the owner's settings, not Mobarchy's code.

~/.config/mobarchy/assistant.ini, [assistant] (the shell writes it, from Frigg's page):

    name      what it is called and calls itself (Mobarchy's: Frigg)
    voice     phone       the phone's own speech (whisper.cpp, Piper): no account
              elevenlabs  a live ElevenLabs agent (ELEVENLABS_API_KEY; `live setup`)
    language  auto (the system's) or a code: no, en, de, ...
    wake      off | always | charging (the shell's: when the wake phrase is listened for)

The wake phrase is "Hei <name>" ("Hey <name>" in English), with a model for it: a phrase
with none (wake/hei_<name>.onnx; agent/wakeword trains them) can't wake it.
"""
from __future__ import annotations

import configparser
import os
import re
from dataclasses import dataclass
from pathlib import Path

PATH = Path.home() / ".config/mobarchy/assistant.ini"
DEFAULT_NAME = "Frigg"
VOICES = ("phone", "elevenlabs")
# languages by their code, as they are named to a model
LANGUAGE_NAMES = {"no": "Norwegian (bokmål)", "nb": "Norwegian (bokmål)", "nn": "Norwegian (nynorsk)",
                  "en": "English", "sv": "Swedish", "da": "Danish", "de": "German", "fr": "French",
                  "es": "Spanish", "it": "Italian", "nl": "Dutch", "fi": "Finnish", "pl": "Polish",
                  "pt": "Portuguese"}


@dataclass(frozen=True)
class Assistant:
    name: str = DEFAULT_NAME
    voice: str = "phone"
    language_setting: str = "auto"

    @property
    def language(self) -> str:
        """A two-letter code: the setting, else the system's (LANG), else English."""
        if self.language_setting and self.language_setting != "auto":
            return self.language_setting
        code = os.environ.get("LANG", "").split("_")[0].split(".")[0].lower()
        return code if re.fullmatch(r"[a-z]{2}", code) else "en"

    @property
    def language_name(self) -> str:
        return LANGUAGE_NAMES.get(self.language, self.language)

    @property
    def wake_phrase(self) -> str:
        greeting = "Hei" if self.language in ("no", "nb", "nn", "da", "sv") else "Hey"
        return f"{greeting} {self.name}"

    @property
    def wake_model(self) -> str:
        """The wake phrase's model's file name: hei_<name>.onnx (lower case, ASCII)."""
        slug = re.sub(r"[^a-z0-9]+", "_", self.name.lower()).strip("_")
        return f"hei_{slug}.onnx"


def load(path: Path = PATH) -> Assistant:
    cp = configparser.ConfigParser()
    try:
        cp.read(path, encoding="utf-8")
    except configparser.Error:
        return Assistant()
    s = cp["assistant"] if cp.has_section("assistant") else {}
    name = (s.get("name") or "").strip()[:40] or DEFAULT_NAME
    voice = s.get("voice", "phone")
    if voice not in VOICES:
        voice = "phone"
    language = (s.get("language") or "auto").strip().lower()
    if language != "auto" and not re.fullmatch(r"[a-z]{2}", language):
        language = "auto"
    return Assistant(name=name, voice=voice, language_setting=language)

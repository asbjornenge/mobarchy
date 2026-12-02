"""The agents the owner can choose between (ADR 0010), behind one event stream.

    claude   the owner's own Claude Code (their Claude account), `claude -p`
    openai   the owner's own Codex (their OpenAI account), `codex exec --json`
    local    a small model on the phone (llama.cpp), the offline fallback (local.py)
    api      the Anthropic API with a key (runtime.py)

Logins belong to the tools (~/.claude, ~/.codex), with one exception: Claude's is a
one-year token of Claude Code's own making (`claude setup-token`), which Claude Code does
not keep and Mobarchy does, beside the owner's API keys (ADR 0010, 2026-11-12). Every agent
gets the phone's MCP server (mobarchy-mcp) as its tools.
"""

from __future__ import annotations

import asyncio
import fcntl
import json
import os
import pty
import re
import shutil
import socket
import struct
import sys
import tempfile
import termios
import time
import uuid
from collections.abc import AsyncIterator
from dataclasses import asdict, dataclass, replace, field
from pathlib import Path

from . import local
from .config import Config
from .conversations import Conversation
from .runtime import SCREEN_TOOLS, SYSTEM_PROMPT, Event, EventHandler, _describe_tool_call, _emit, run_task

STATE_FILE = Path.home() / ".config/mobarchy/agent-state.json"
# Where agents run: their own directory, so no project files are picked up.
WORKDIR = Path.home() / ".local/share/mobarchy/agent"


@dataclass
class Status:
    id: str
    name: str
    installed: bool
    ready: bool          # can run a task now
    detail: str = ""     # e.g. the account, or what is missing
    available: bool = True  # supported in this build


# --- state ---------------------------------------------------------------------------------

# The Claude models the owner chooses between (Claude Code's aliases: the latest of each),
# for the chat and for Frigg; "" for the chat is Claude Code's own default (the account's).
CLAUDE_MODELS = {"opus": "Opus", "sonnet": "Sonnet", "haiku": "Haiku"}
FRIGG_DEFAULT_MODEL = "sonnet"


@dataclass
class State:
    active: str | None = None
    conversation: str | None = None  # the current one (conversations.py)
    # {"chat": alias or "", "frigg": alias}
    models: dict = field(default_factory=dict)

    @classmethod
    def load(cls) -> State:
        try:
            data = json.loads(STATE_FILE.read_text())
            return cls(active=data.get("active"), conversation=data.get("conversation"),
                       models=dict(data.get("models") or {}))
        except (OSError, ValueError):
            return cls()

    def model(self, which: str) -> str:
        """The chosen model for "chat" or "frigg" (an alias; "" for the chat: the default)."""
        chosen = self.models.get(which, "")
        if chosen in CLAUDE_MODELS:
            return chosen
        return FRIGG_DEFAULT_MODEL if which == "frigg" else ""

    def save(self) -> None:
        STATE_FILE.parent.mkdir(parents=True, exist_ok=True)
        tmp = STATE_FILE.with_suffix(".tmp")
        tmp.write_text(json.dumps(asdict(self), indent=2))
        tmp.replace(STATE_FILE)


# --- Claude (Claude Code) -------------------------------------------------------------------

CLAUDE_INSTALLER = "https://claude.ai/install.sh"


def claude_bin() -> str | None:
    use_claude_token()      # (whoever is about to start it: with the owner's login)
    found = shutil.which("claude")
    if found:
        return found
    local = Path.home() / ".local/bin/claude"
    return str(local) if local.exists() else None


# The owner's login to Claude: a token that lasts a year (`claude setup-token`), kept here
# and given to Claude Code in its environment. Claude Code's ordinary login (`auth login`)
# runs out when it has not been renewed for a while, and then nothing works until the owner
# logs in again: found out of the house, with people watching (2026-11-12).
CLAUDE_TOKEN = Path.home() / ".config/mobarchy/claude-token"
CLAUDE_TOKEN_DAYS = 365
CLAUDE_TOKEN_WARN_DAYS = 30
CLAUDE_TOKEN_ENV = "CLAUDE_CODE_OAUTH_TOKEN"
_TOKEN_RE = re.compile(r"sk-ant-oat\d\d-[A-Za-z0-9_-]{20,}")
# (a terminal's hyperlink: the whole address, whatever the screen's width did to its text)
_OSC8_RE = re.compile(r"\x1b\]8;[^;\x07\x1b]*;(https://[^\x07\x1b]+)(?:\x07|\x1b\\)")
_ANSI_RE = re.compile(r"\x1b\][^\x07\x1b]*(?:\x07|\x1b\\)|\x1b\[[0-9;?<>=]*[ -/]*[@-~]|\x1b[@-Z\\-_]")
_token_from_file = False


def claude_token_expires() -> float | None:
    """When the kept token stops working (it is not asked of Anthropic: a year from when
    it was made), or None with none kept."""
    try:
        return CLAUDE_TOKEN.stat().st_mtime + CLAUDE_TOKEN_DAYS * 86400
    except OSError:
        return None


def use_claude_token() -> None:
    """The kept token into this process's environment, where every `claude` started from
    here finds it. One the owner set there themselves is left alone."""
    global _token_from_file
    try:
        token = CLAUDE_TOKEN.read_text().strip()
    except OSError:
        token = ""
    if token and (_token_from_file or not os.environ.get(CLAUDE_TOKEN_ENV)):
        os.environ[CLAUDE_TOKEN_ENV] = token
        _token_from_file = True
    elif not token and _token_from_file:
        os.environ.pop(CLAUDE_TOKEN_ENV, None)
        _token_from_file = False


def _keep_claude_token(token: str) -> None:
    CLAUDE_TOKEN.parent.mkdir(parents=True, exist_ok=True)
    tmp = CLAUDE_TOKEN.with_suffix(".tmp")
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(token + "\n")
    tmp.replace(CLAUDE_TOKEN)
    use_claude_token()


def _forget_claude_token() -> None:
    CLAUDE_TOKEN.unlink(missing_ok=True)
    use_claude_token()


async def _run(*cmd: str, env: dict | None = None, timeout: float = 30) -> tuple[int, str]:
    proc = await asyncio.create_subprocess_exec(
        *cmd, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT,
        stdin=asyncio.subprocess.DEVNULL, env=env)
    try:
        out, _ = await asyncio.wait_for(proc.communicate(), timeout)
    except TimeoutError:
        proc.kill()
        return -1, "timed out"
    return proc.returncode or 0, out.decode(errors="replace")


async def claude_status() -> Status:
    s = Status("claude", "Claude", installed=False, ready=False)
    exe = claude_bin()
    if not exe:
        s.detail = "Claude Code is not installed"
        return s
    s.installed = True
    use_claude_token()
    expires = claude_token_expires() if _token_from_file else None
    if expires is not None and time.time() >= expires:
        s.detail = "the login has run out: log in again"
        return s
    code, out = await _run(exe, "auth", "status", "--json")
    try:
        auth = json.loads(out)
    except ValueError:
        s.detail = "cannot read the Claude Code login state"
        return s
    s.ready = bool(auth.get("loggedIn"))
    if s.ready:
        who = auth.get("email") or auth.get("account", {}).get("email") or ""
        plan = auth.get("subscriptionType") or ""
        if not plan and auth.get("authMethod") not in (None, "", "oauth_token"):
            plan = auth["authMethod"]
        until = ""
        if expires is not None:
            # (said from a month before it runs out: time to log in again at home)
            day = time.strftime("%-d %B %Y", time.localtime(expires))
            until = f"log in again before {day}" if expires - time.time() < CLAUDE_TOKEN_WARN_DAYS * 86400 \
                else f"logged in until {day}"
        s.detail = " · ".join(x for x in (who, plan, until) if x)
    else:
        s.detail = "not logged in"
    return s


def parse_claude_stream(line: str) -> tuple[list[Event], str | None]:
    """One line of `claude -p --output-format stream-json` -> events, and the session id
    if the line carries one."""
    try:
        msg = json.loads(line)
    except ValueError:
        return [], None
    session = msg.get("session_id")
    kind = msg.get("type")
    events: list[Event] = []
    if kind == "assistant":
        for block in msg.get("message", {}).get("content", []):
            if block.get("type") == "text" and block.get("text", "").strip():
                events.append(Event("text", block["text"].strip()))
            elif block.get("type") == "tool_use":
                name = block.get("name", "")
                name = name.removeprefix("mcp__mobarchy__")
                events.append(Event("tool", _describe_tool_call(name, block.get("input") or {}),
                                    screen=name in SCREEN_TOOLS))
    elif kind == "result":
        text = (msg.get("result") or "").strip()
        if msg.get("is_error") or msg.get("subtype", "success") != "success":
            events.append(Event("error", text or f"Claude stopped ({msg.get('subtype')})"))
        else:
            events.append(Event("done", text))
    return events, session


# The owner's MCP servers in Claude Code (claude.ai connectors such as Gmail, and any they add):
# the agent may use them. dontAsk needs a rule per server (no wildcards there); `claude mcp
# list` names them, slowly (it checks each), so the list is kept for a while.
CONNECTORS_CACHE = Path.home() / ".cache/mobarchy/claude-mcp-servers.json"
CONNECTORS_MAX_AGE = 6 * 3600


def parse_mcp_list(output: str) -> list[str]:
    """`claude mcp list` -> the servers' tool prefixes ("claude.ai Google Drive: https://... - ✔
    Connected" -> "mcp__claude_ai_Google_Drive"). Mobarchy's own (mobarchy) is left out."""
    servers = []
    for line in output.splitlines():
        m = re.match(r"^(.+?): (?:https?://|/|\S+ ).* - ", line)
        if not m:
            continue
        name = re.sub(r"[^A-Za-z0-9_-]", "_", m.group(1).strip())
        if name != "mobarchy":
            servers.append(f"mcp__{name}")
    return servers


async def _refresh_connectors(exe: str) -> list[str]:
    code, out = await _run(exe, "mcp", "list", timeout=90)
    servers = parse_mcp_list(out) if code == 0 else []
    if code == 0:
        CONNECTORS_CACHE.parent.mkdir(parents=True, exist_ok=True)
        CONNECTORS_CACHE.write_text(json.dumps(servers))
    return servers


async def claude_connectors(exe: str) -> list[str]:
    """The owner's MCP servers' allow rules: from the cache (refreshed in the background when
    old), or asked for now the first time."""
    try:
        servers = json.loads(CONNECTORS_CACHE.read_text())
        if time.time() - CONNECTORS_CACHE.stat().st_mtime > CONNECTORS_MAX_AGE:
            asyncio.get_running_loop().create_task(_refresh_connectors(exe))
        return servers
    except (OSError, ValueError):
        return await _refresh_connectors(exe)


async def claude_command(exe: str, config: Config, system_prompt: str = SYSTEM_PROMPT) -> list[str]:
    """Claude Code as the phone's agent, up to its prompt (`-p PROMPT`, or stream-json input
    for a conversation that stays open: Frigg, ADR 0026)."""
    mcp = {"mcpServers": {"mobarchy": {"type": "http", "url": config.mcp_url}}}
    # The phone's tools; Claude Code's file tools for its own memory only (what it keeps
    # about the owner across conversations); the web (search and read pages: e.g. an image
    # for a theme's wallpaper, ADR 0025); and the owner's own MCP servers (claude.ai
    # connectors: Gmail, Calendar, ...). Everything else is denied (dontAsk).
    memory = "~/.claude/projects/**/memory/**"
    return [exe, "--output-format", "stream-json", "--verbose",
            "--tools", "Read,Write,Edit,WebSearch,WebFetch", "--mcp-config", json.dumps(mcp),
            "--allowedTools", "mcp__mobarchy", f"Read({memory})", f"Write({memory})", f"Edit({memory})",
            "WebSearch", "WebFetch", *(await claude_connectors(exe)),
            "--permission-mode", "dontAsk", "--append-system-prompt", system_prompt]


GUEST = Path.home() / ".local/share/mobarchy/frigg-guest"


def claude_guest(exe: str, config: Config, system_prompt: str) -> tuple[list[str], dict[str, str], Path]:
    """Claude Code for a voice Frigg didn't recognise on a locked phone (ADR 0026): (command,
    environment, working dir). A configuration of its own (the owner's login only: none of
    their memory, history or MCP servers), the web, and the phone's harmless tools
    (mobarchy-mcp checks ?voice=guest)."""
    config_dir = GUEST / "config"
    config_dir.mkdir(parents=True, exist_ok=True)
    (GUEST / "work").mkdir(exist_ok=True)
    credentials = config_dir / ".credentials.json"
    if not credentials.is_symlink():
        credentials.unlink(missing_ok=True)
        credentials.symlink_to(Path.home() / ".claude/.credentials.json")
    url = f"{config.mcp_url}{'&' if '?' in config.mcp_url else '?'}voice=guest"
    mcp = {"mcpServers": {"mobarchy": {"type": "http", "url": url}}}
    cmd = [exe, "--output-format", "stream-json", "--verbose",
           "--tools", "WebSearch,WebFetch", "--mcp-config", json.dumps(mcp), "--strict-mcp-config",
           "--allowedTools", "mcp__mobarchy", "WebSearch", "WebFetch",
           "--permission-mode", "dontAsk", "--append-system-prompt", system_prompt]
    return cmd, {**os.environ, "CLAUDE_CONFIG_DIR": str(config_dir)}, GUEST / "work"


async def claude_run(prompt: str, config: Config, on_event: EventHandler, resume: str | None) -> str | None:
    exe = claude_bin()
    if not exe:
        await _emit(on_event, Event("error", "Claude Code is not installed. Choose Claude to set it up."))
        return None
    WORKDIR.mkdir(parents=True, exist_ok=True)
    cmd = [*await claude_command(exe, config), "-p", prompt]
    if model := State.load().model("chat"):
        cmd += ["--model", model]
    if resume:
        cmd += ["--resume", resume]
    # (a step the owner approves waits for them: up to two minutes, then root)
    env = {**os.environ, "MCP_TOOL_TIMEOUT": "600000"}
    proc = await asyncio.create_subprocess_exec(
        *cmd, cwd=WORKDIR, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.PIPE,
        stdin=asyncio.subprocess.DEVNULL, limit=16 * 1024 * 1024, env=env)
    session = None
    finished = False
    last_text = ""
    assert proc.stdout is not None
    async for raw in proc.stdout:
        events, sid = parse_claude_stream(raw.decode(errors="replace"))
        session = sid or session
        for e in events:
            if e.kind == "text":
                last_text = e.text
            elif e.kind == "done" and e.text == last_text:
                e = Event("done", "")  # the final message was already shown as text
            finished |= e.kind in ("done", "error")
            await _emit(on_event, e)
    err = (await proc.stderr.read()).decode(errors="replace").strip() if proc.stderr else ""
    code = await proc.wait()
    if not finished:
        await _emit(on_event, Event("error", err.splitlines()[-1] if err else f"Claude Code exited ({code})"))
    return session


async def _stream_lines(proc: asyncio.subprocess.Process) -> AsyncIterator[str]:
    assert proc.stdout is not None
    buf = b""
    while True:
        chunk = await proc.stdout.read(256)
        if not chunk:
            break
        buf += chunk
        # Installers and login prompts print partial lines ("Paste code here >").
        while b"\n" in buf or b"\r" in buf:
            cut = min(i for i in (buf.find(b"\n"), buf.find(b"\r")) if i >= 0)
            line, buf = buf[:cut], buf[cut + 1:]
            yield line.decode(errors="replace")
    if buf:
        yield buf.decode(errors="replace")


async def claude_setup(on_event: EventHandler) -> bool:
    """Install Claude Code if needed (Anthropic's own installer), then log in with Claude
    Code's own login, which opens the browser and completes there (localhost callback)."""
    if not claude_bin():
        await _emit(on_event, Event("text", "Installing Claude Code (from Anthropic) …"))
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "install.sh"
            code, out = await _run("curl", "-fsSL", CLAUDE_INSTALLER, "-o", str(script), timeout=60)
            if code != 0:
                await _emit(on_event, Event("error", "Cannot download the Claude Code installer (is the phone online?)."))
                return False
            code, out = await _run("bash", str(script), timeout=600)
            if code != 0 or not claude_bin():
                last = out.strip().splitlines()[-1] if out.strip() else "unknown error"
                await _emit(on_event, Event("error", f"Installing Claude Code failed: {last}"))
                return False
        await _emit(on_event, Event("tool", "Claude Code installed"))
    if (await claude_status()).ready:
        return True

    await _emit(on_event, Event("text", "Opening the Claude login page in the browser. Log in there, then come back."))
    return await _claude_token_login(on_event) and (await claude_status()).ready


async def _stdin_lines() -> AsyncIterator[str]:
    loop = asyncio.get_running_loop()
    reader = asyncio.StreamReader()
    await loop.connect_read_pipe(lambda: asyncio.StreamReaderProtocol(reader), sys.stdin)
    while line := await reader.readline():
        yield line.decode(errors="replace")


async def _claude_token_login(on_event: EventHandler, codes: AsyncIterator[str] | None = None,
                              timeout: float = 900) -> bool:
    """`claude setup-token`, driven: its login page opened in the browser, the code that
    page ends on (typed or pasted in the shell: our stdin, a line) handed to it, and the token
    it then shows kept. It draws a terminal's screen and wants a terminal, so it gets one (a
    wide one: a token broken over lines is not a token)."""
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 50, 2000, 0, 0))
    # The tool opens a page itself (its "browser" is given the address), one that comes back
    # to the tool on its own when the owner has logged in: no code to copy. That address is
    # not opened here but handed on (the "url" event): whoever shows the login opens it, when
    # it is out of the page's way (the shell's conversation lay over the browser, and the
    # page under it was never seen). The address the tool also shows on its screen is for
    # when it had no browser to ask: that one ends on a code to paste.
    handed = Path(tempfile.mkdtemp(prefix="mobarchy-login-"))
    (handed / "browser").write_text('#!/bin/sh\nprintf "%s\\n" "$1" > "$MOBARCHY_LOGIN_URL"\n')
    (handed / "browser").chmod(0o700)
    env = dict(os.environ, BROWSER=str(handed / "browser"), MOBARCHY_LOGIN_URL=str(handed / "url"),
               TERM="xterm-256color")
    env.pop(CLAUDE_TOKEN_ENV, None)
    try:
        proc = await asyncio.create_subprocess_exec(
            claude_bin(), "setup-token", stdin=slave, stdout=slave, stderr=slave, env=env,
            start_new_session=True)
    finally:
        os.close(slave)

    def handed_url() -> str:
        try:
            return (handed / "url").read_text().strip()
        except OSError:
            return ""
    loop = asyncio.get_running_loop()
    chunks: asyncio.Queue[bytes] = asyncio.Queue()

    def readable() -> None:
        try:
            data = os.read(master, 65536)
        except OSError:        # (the other end closed: the tool is gone)
            data = b""
        if not data:
            loop.remove_reader(master)
        chunks.put_nowait(data)

    loop.add_reader(master, readable)

    async def forward() -> None:
        async for line in (codes if codes is not None else _stdin_lines()):
            if line.strip() and proc.returncode is None:
                os.write(master, line.strip().encode() + b"\r")

    forwarding = asyncio.create_task(forward())
    seen, told, token = "", False, ""
    shown_at = None     # when the tool's screen first showed its address
    deadline = loop.time() + timeout
    try:
        while True:
            # (a token seen: a moment more, for the rest of it if it came in two pieces)
            wait = 1.5 if token else min(0.5, deadline - loop.time())
            if wait <= 0:
                await _emit(on_event, Event("error", "The login was not completed in time."))
                return False
            try:
                data = await asyncio.wait_for(chunks.get(), wait)
            except TimeoutError:
                if token:
                    break
                data = None
            if data == b"":
                break
            if data:
                seen += data.decode(errors="replace")
            if not told:
                shown = _OSC8_RE.search(seen)
                if shown and shown_at is None:
                    shown_at = loop.time()
                # (the page that needs no code; or, the tool not having asked for a browser
                # in three seconds, the one that ends on a code)
                url = handed_url() or (shown.group(1) if shown and loop.time() - shown_at > 3 else "")
                if url:
                    told = True
                    await _emit(on_event, Event("url", url))
                    await _emit(on_event, Event("code", "If the login page shows a code, paste it here."))
            found = _TOKEN_RE.findall(_ANSI_RE.sub("", seen))
            if found:
                token = max(found, key=len)
        if not token:
            last = [ln.strip() for ln in _ANSI_RE.sub("", seen).splitlines() if ln.strip()]
            await _emit(on_event, Event("error", "The login did not give a token"
                                        + (f": {last[-1][:200]}" if last else ".")))
            return False
        _keep_claude_token(token)
        return True
    finally:
        forwarding.cancel()
        try:
            loop.remove_reader(master)
        except (OSError, ValueError):
            pass
        if proc.returncode is None:
            proc.terminate()
            try:
                await asyncio.wait_for(proc.wait(), 5)
            except TimeoutError:
                proc.kill()
        os.close(master)
        shutil.rmtree(handed, ignore_errors=True)


async def _forward_stdin(proc: asyncio.subprocess.Process) -> None:
    """Lines on our stdin (the shell's code field) go to the login process: the manual login
    flow ends on a page with a code to paste into the tool."""
    loop = asyncio.get_running_loop()
    reader = asyncio.StreamReader()
    await loop.connect_read_pipe(lambda: asyncio.StreamReaderProtocol(reader), sys.stdin)
    while line := await reader.readline():
        if proc.stdin and proc.returncode is None:
            proc.stdin.write(line)
            await proc.stdin.drain()


async def _login(proc: asyncio.subprocess.Process, on_event: EventHandler, url_marker: str,
                 wants_code: bool) -> bool:
    forward = asyncio.create_task(_forward_stdin(proc)) if wants_code else None

    async def watch():
        async for line in _stream_lines(proc):
            if url_marker in line:
                url = line.split(url_marker, 1)[1].strip().split()[0] if url_marker.endswith(":") \
                    else next((w for w in line.split() if w.startswith(url_marker)), "")
                if url:
                    await _emit(on_event, Event("url", url))
                    # (Claude Code's "Paste code here if prompted > " has no newline: it never
                    # comes as a line. Its login page shows the code to paste.)
                    if wants_code:
                        await _emit(on_event, Event("code", "If the login page shows a code, paste it here."))
        return await proc.wait()

    try:
        await asyncio.wait_for(watch(), 900)
        return proc.returncode == 0
    except TimeoutError:
        proc.kill()
        await _emit(on_event, Event("error", "The login was not completed in time."))
        return False
    finally:
        if forward:
            forward.cancel()


# --- OpenAI (Codex) -------------------------------------------------------------------------

CODEX_RELEASE = ("https://github.com/openai/codex/releases/latest/download/"
                 "codex-{arch}-unknown-linux-musl.tar.gz")


def codex_bin() -> str | None:
    found = shutil.which("codex")
    if found:
        return found
    local = Path.home() / ".local/bin/codex"
    return str(local) if local.exists() else None


async def codex_status() -> Status:
    s = Status("openai", "OpenAI", installed=False, ready=False)
    exe = codex_bin()
    if not exe:
        s.detail = "Codex is not installed"
        return s
    s.installed = True
    code, out = await _run(exe, "login", "status")
    text = out.strip().splitlines()[-1] if out.strip() else ""
    s.ready = code == 0 and "not logged in" not in text.lower()
    # "Logged in using ChatGPT" / "Logged in using an API key - sk-…": keep the method only.
    s.detail = text.split(" - ")[0].removeprefix("Logged in using ") if s.ready else "not logged in"
    return s


def parse_codex_stream(line: str) -> tuple[list[Event], str | None]:
    """One line of `codex exec --json` -> events, and the thread id if the line has one."""
    try:
        msg = json.loads(line)
    except ValueError:
        return [], None
    kind = msg.get("type", "")
    thread = msg.get("thread_id") if kind == "thread.started" else None
    events: list[Event] = []
    item = msg.get("item") or {}
    if kind == "item.completed" and item.get("type") == "agent_message" and item.get("text", "").strip():
        events.append(Event("text", item["text"].strip()))
    elif kind == "item.started" and item.get("type") == "mcp_tool_call":
        events.append(Event("tool", _describe_tool_call(item.get("tool", ""), item.get("arguments") or {}),
                            screen=item.get("tool", "") in SCREEN_TOOLS))
    elif kind == "item.started" and item.get("type") == "command_execution":
        events.append(Event("tool", f"$ {item.get('command', '')}"))
    elif kind == "turn.completed":
        # Codex has no final-answer event: its last message (already shown) is the answer.
        events.append(Event("done", ""))
    elif kind == "turn.failed":
        events.append(Event("error", (msg.get("error") or {}).get("message", "Codex failed")))
    elif kind == "error":
        events.append(Event("error", msg.get("message", "Codex error")))
    return events, thread


async def codex_run(prompt: str, config: Config, on_event: EventHandler, resume: str | None) -> str | None:
    exe = codex_bin()
    if not exe:
        await _emit(on_event, Event("error", "Codex is not installed. Choose OpenAI to set it up."))
        return None
    WORKDIR.mkdir(parents=True, exist_ok=True)
    args = ["--json", "--skip-git-repo-check",
            # The phone's tools. Codex's own shell runs read-only and never asks.
            "-c", f'mcp_servers.mobarchy.url="{config.mcp_url}"',
            # (a step the owner approves waits for them: up to two minutes, then root)
            "-c", "mcp_servers.mobarchy.tool_timeout_sec=600",
            "-c", 'approval_policy="never"', "-s", "read-only",
            # (and the web: search, e.g. an image for a theme's wallpaper)
            "-c", "tools.web_search=true",
            "-c", "instructions=" + json.dumps(SYSTEM_PROMPT)]
    cmd = [exe, "exec", *args, "resume", resume, prompt] if resume else [exe, "exec", *args, prompt]
    proc = await asyncio.create_subprocess_exec(
        *cmd, cwd=WORKDIR, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.PIPE,
        stdin=asyncio.subprocess.DEVNULL, limit=16 * 1024 * 1024)
    thread = resume
    finished = False
    assert proc.stdout is not None
    async for raw in proc.stdout:
        events, tid = parse_codex_stream(raw.decode(errors="replace"))
        thread = tid or thread
        for e in events:
            finished |= e.kind in ("done", "error")
            await _emit(on_event, e)
    err = (await proc.stderr.read()).decode(errors="replace").strip() if proc.stderr else ""
    code = await proc.wait()
    if not finished:
        await _emit(on_event, Event("error", err.splitlines()[-1] if err else f"Codex exited ({code})"))
    return thread


async def codex_setup(on_event: EventHandler) -> bool:
    """Install Codex if needed (OpenAI's release binary), then log in with Codex's own
    login, which opens the browser and completes there (localhost callback)."""
    if not codex_bin():
        await _emit(on_event, Event("text", "Installing Codex (from OpenAI) …"))
        arch = os.uname().machine
        dest = Path.home() / ".local/bin"
        dest.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory() as tmp:
            tgz = Path(tmp) / "codex.tgz"
            code, _ = await _run("curl", "-fsSL", "-o", str(tgz), CODEX_RELEASE.format(arch=arch), timeout=300)
            if code != 0:
                await _emit(on_event, Event("error", "Cannot download Codex (is the phone online?)."))
                return False
            code, out = await _run("tar", "-xzf", str(tgz), "-C", tmp)
            binary = Path(tmp) / f"codex-{arch}-unknown-linux-musl"
            if code != 0 or not binary.exists():
                await _emit(on_event, Event("error", f"Unpacking Codex failed: {out.strip()}"))
                return False
            shutil.copy(binary, dest / "codex")
            (dest / "codex").chmod(0o755)
        await _emit(on_event, Event("tool", "Codex installed"))
    if (await codex_status()).ready:
        return True

    await _emit(on_event, Event("text", "Opening the OpenAI login page in the browser. Log in there, then come back."))
    env = dict(os.environ, BROWSER="mobarchy-open")
    proc = await asyncio.create_subprocess_exec(
        codex_bin(), "login", stdin=asyncio.subprocess.DEVNULL,
        stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT, env=env)
    # Codex's page always calls back to localhost: no code to paste.
    return await _login(proc, on_event, url_marker="https://auth.openai.com", wants_code=False) \
        and (await codex_status()).ready


# --- local ----------------------------------------------------------------------------------

async def local_status() -> Status:
    s = Status("local", "Local agent", installed=local.installed(), ready=local.installed())
    if s.ready:
        s.detail = f"{local.MODEL_NAME} on the phone · works offline"
    elif not local.server_bin():
        s.detail = "llama.cpp is not installed"
        s.available = False
    else:
        s.detail = f"downloads {local.MODEL_NAME} (2.5 GB)"
    return s


async def local_run(prompt: str, config: Config, on_event: EventHandler, conv: Conversation) -> None:
    """The local model has no session of its own: it gets the conversation so far (every
    agent's turns) as its history."""
    history = [{"role": "system", "content": local.LOCAL_PROMPT}]
    for t in conv.turns[:-1]:  # the last turn is this prompt
        if t.role == "user":
            history.append({"role": "user", "content": t.text})
        elif t.role == "assistant":
            history.append({"role": "assistant", "content": t.text})
    await local.run(prompt, config, on_event, history[-41:] if len(history) > 41 else history)


def online(timeout: float = 2.0) -> bool:
    """A quick reachability check (no DNS): can we open a connection to the internet?"""
    for host in ("1.1.1.1", "8.8.8.8"):
        try:
            with socket.create_connection((host, 443), timeout=timeout):
                return True
        except OSError:
            continue
    return False


# --- the others -----------------------------------------------------------------------------

async def api_status(config: Config) -> Status:
    ready = config.has_credentials()
    return Status("api", "Anthropic API", installed=True, ready=ready,
                  detail="API key set" if ready else "no ANTHROPIC_API_KEY in ~/.config/mobarchy/agent.env")


async def statuses(config: Config) -> list[Status]:
    return [
        await claude_status(),
        await codex_status(),
        await local_status(),
        await api_status(config),
    ]


async def logout(agent: str, on_event: EventHandler) -> bool:
    """Log out of a cloud agent's account on the phone (Claude Code's or Codex's own login)."""
    exe = {"claude": claude_bin, "openai": codex_bin}.get(agent)
    path = exe() if exe else None
    if not path:
        await _emit(on_event, Event("error", f"There is no login to leave for {agent}."))
        return False
    args = ["auth", "logout"] if agent == "claude" else ["logout"]
    if agent == "claude":
        _forget_claude_token()
    proc = await asyncio.create_subprocess_exec(path, *args, stdout=asyncio.subprocess.PIPE,
                                                stderr=asyncio.subprocess.STDOUT)
    out, _ = await proc.communicate()
    if proc.returncode != 0:
        await _emit(on_event, Event("error", out.decode(errors="replace").strip() or "logout failed"))
        return False
    await _emit(on_event, Event("done", "Logged out."))
    return True


async def setup(agent: str, on_event: EventHandler) -> bool:
    if agent == "claude":
        ok = await claude_setup(on_event)
    elif agent == "openai":
        ok = await codex_setup(on_event)
    elif agent == "local":
        ok = await local.setup(on_event)
    else:
        await _emit(on_event, Event("error", f"Setting up {agent} is not supported yet."))
        return False
    if ok:
        st = State.load()
        st.active = agent
        st.save()
        s = await {"claude": claude_status, "openai": codex_status, "local": local_status}[agent]()
        await _emit(on_event, Event("done", f"{s.name} is ready{(' (' + s.detail + ')') if s.detail else ''}."))
    return ok


def current_conversation(new: bool = False) -> Conversation:
    st = State.load()
    conv = None if new or not st.conversation else Conversation.load(st.conversation)
    if conv is None:
        conv = Conversation()
        conv.save()     # (at once: the chat and Frigg must find the same one)
        st.conversation = conv.id
        st.save()
    return conv


def task_url(url: str) -> str:
    """The MCP server's URL naming a new task (mobarchy-mcp keeps "allowed for this task" per task)."""
    return f"{url}{'&' if '?' in url else '?'}task={uuid.uuid4().hex}"


async def run(prompt: str, config: Config, on_event: EventHandler, agent: str | None = None,
              new_conversation: bool = False) -> None:
    st = State.load()
    agent = agent or st.active
    if not agent:
        await _emit(on_event, Event("error", "No agent chosen yet. Choose one on the home screen."))
        return
    # Without a network, the cloud agents can't answer: the local one does (if it is there).
    if agent in ("claude", "openai", "api") and not online() and local.installed():
        await _emit(on_event, Event("tool", "offline: the local agent answers"))
        agent = "local"

    conv = current_conversation(new_conversation)
    conv.add("user", prompt, agent)
    conv.save()

    # Everything the agent says or does goes into the conversation as well.
    async def record(e: Event) -> None:
        role = {"text": "assistant", "tool": "tool", "error": "error"}.get(e.kind)
        if e.kind == "done" and e.text:
            role = "assistant"
        if role:
            conv.add(role, e.text, agent)
            conv.save()
        await _emit(on_event, e)

    # This run is a task of its own to the phone's tools: what the owner allows "for this
    # task" ends with it (ADR 0024).
    config = replace(config, mcp_url=task_url(config.mcp_url))
    resume = conv.sessions.get(agent)
    bridged = conv.bridged_prompt(agent, prompt)
    session = None
    if agent == "local":
        await local_run(prompt, config, record, conv)
    elif agent == "claude":
        session = await claude_run(bridged, config, record, resume)
    elif agent == "openai":
        session = await codex_run(bridged, config, record, resume)
    elif agent == "api":
        await run_task(bridged, config, record)
    else:
        await _emit(on_event, Event("error", f"The {agent} agent is not available yet."))
    if session:
        conv.sessions[agent] = session
    conv.seen[agent] = len(conv.turns)
    conv.save()

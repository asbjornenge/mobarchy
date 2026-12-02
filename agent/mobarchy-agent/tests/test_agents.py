"""The Claude Code backend's stream parsing and the agent state, without Claude Code."""

import json

from mobarchy_agent import agents


def line(obj):
    return json.dumps(obj)


def test_stream_assistant_text_and_tool():
    events, sid = agents.parse_claude_stream(line({
        "type": "assistant", "session_id": "s1",
        "message": {"content": [
            {"type": "text", "text": "Looking at the screen."},
            {"type": "tool_use", "name": "mcp__mobarchy__tap", "input": {"x": 10, "y": 20}},
        ]},
    }))
    assert sid == "s1"
    assert [(e.kind, e.text) for e in events] == [
        ("text", "Looking at the screen."),
        ("tool", 'tap {"x":10,"y":20}'),
    ]


def test_stream_result_success_and_error():
    events, _ = agents.parse_claude_stream(line({"type": "result", "subtype": "success",
                                                 "is_error": False, "result": "Done.", "session_id": "s1"}))
    assert [(e.kind, e.text) for e in events] == [("done", "Done.")]
    events, _ = agents.parse_claude_stream(line({"type": "result", "subtype": "success", "is_error": True,
                                                 "result": "Not logged in · Please run /login"}))
    assert events[0].kind == "error" and "login" in events[0].text
    events, _ = agents.parse_claude_stream(line({"type": "result", "subtype": "error_max_turns", "is_error": False}))
    assert events[0].kind == "error"


def test_stream_ignores_noise():
    assert agents.parse_claude_stream("not json") == ([], None)
    events, sid = agents.parse_claude_stream(line({"type": "system", "subtype": "init", "session_id": "s2"}))
    assert events == [] and sid == "s2"


def test_state_roundtrip(tmp_path, monkeypatch):
    monkeypatch.setattr(agents, "STATE_FILE", tmp_path / "state.json")
    assert agents.State.load().active is None
    st = agents.State(active="claude", conversation="abc")
    st.save()
    again = agents.State.load()
    assert again.active == "claude" and again.conversation == "abc"


def test_codex_stream():
    events, tid = agents.parse_codex_stream(line({"type": "thread.started", "thread_id": "t1"}))
    assert tid == "t1" and events == []
    events, _ = agents.parse_codex_stream(line({"type": "item.started", "item": {
        "id": "i1", "type": "mcp_tool_call", "server": "mobarchy", "tool": "screenshot", "arguments": {}}}))
    assert [(e.kind, e.text) for e in events] == [("tool", "screenshot")]
    events, _ = agents.parse_codex_stream(line({"type": "item.completed", "item": {
        "id": "i2", "type": "agent_message", "text": "Battery is at 100 %."}}))
    assert [(e.kind, e.text) for e in events] == [("text", "Battery is at 100 %.")]
    events, _ = agents.parse_codex_stream(line({"type": "turn.completed", "usage": {}}))
    assert [e.kind for e in events] == ["done"]
    events, _ = agents.parse_codex_stream(line({"type": "turn.failed", "error": {"message": "401 Unauthorized"}}))
    assert events[0].kind == "error" and "401" in events[0].text


def test_local_tool_schema_and_results():
    from types import SimpleNamespace as NS

    from mobarchy_agent import local
    tool = NS(name="tap", description="Tap.", input_schema={"type": "object", "properties": {"x": {"type": "number"}}})
    assert local._openai_tool(tool)["function"]["name"] == "tap"
    result = NS(is_error=False, content=[NS(type="text", text="ok"), NS(type="image")])
    assert local._result_text(result) == "ok\n[an image; you cannot see images]"
    assert local._result_text(NS(is_error=True, content=[NS(type="text", text="denied")])) == "ERROR: denied"


def test_task_url_names_a_new_task():
    from mobarchy_agent.agents import task_url
    a, b = task_url("http://127.0.0.1:8765/mcp"), task_url("http://127.0.0.1:8765/mcp")
    assert a.startswith("http://127.0.0.1:8765/mcp?task=") and a != b
    assert "&task=" in task_url("http://h/mcp?x=1")


def test_mcp_list_names_the_owners_servers():
    from mobarchy_agent.agents import parse_mcp_list
    out = """Checking MCP server health…

claude.ai Claude Docs: https://api.anthropic.com/v1/pages/mcp - ✔ Connected
claude.ai Google Drive: https://drivemcp.googleapis.com/mcp/v1 - ✔ Connected
claude.ai Taghub: https://mcp.taghub.net - ! Needs authentication
mobarchy: http://127.0.0.1:8765/mcp (HTTP) - ✔ Connected
notes: /usr/bin/notes-mcp --stdio - ✔ Connected
"""
    assert parse_mcp_list(out) == ["mcp__claude_ai_Claude_Docs", "mcp__claude_ai_Google_Drive",
                                   "mcp__claude_ai_Taghub", "mcp__notes"]


# --- Claude's login: the one-year token ---------------------------------------------------

FAKE_CLAUDE = r"""#!/usr/bin/env python3
# A stand-in for Claude Code in the tests: setup-token as it draws it, auth status as JSON.
import json, os, sys
if sys.argv[1:] == ["setup-token"]:
    assert os.isatty(0) and os.isatty(1), "wants a terminal"
    assert "CLAUDE_CODE_OAUTH_TOKEN" not in os.environ
    cols = os.get_terminal_size().columns
    sys.stdout.write("\x1b[?25l\x1b[1mWelcome\x1b[22m\x1b[1Cto\x1b[1CClaude\r\n")
    url = "https://claude.com/cai/oauth/authorize?code=true&client_id=x&state=abc"
    sys.stdout.write("Browser didn't open? Use the url below\r\n\x1b]8;id=1;" + url + "\x07" + url[:40] + "\r\n" + url[40:] + "\x1b]8;;\x07\r\n")
    sys.stdout.write("Paste code here if prompted > ")
    sys.stdout.flush()
    if os.environ.get("FAKE_OPENS_BROWSER"):
        import subprocess
        subprocess.run([os.environ["BROWSER"], url.replace("state=abc", "state=auto")], check=True)
    code = sys.stdin.readline().strip()
    if code != "the-code":
        sys.stdout.write("\r\n\x1b[31mInvalid code\x1b[39m\r\n"); sys.exit(1)
    token = "sk-ant-oat01-" + "Ab1_-" * 20
    assert cols > len(token) + 10
    sys.stdout.write("\r\n\x1b[32m✓\x1b[39m Long-lived token created\r\n\r\n")
    sys.stdout.write(token[:30]); sys.stdout.flush()
    import time; time.sleep(0.3)
    sys.stdout.write(token[30:] + "\r\n\r\nStore this token securely.\r\n"); sys.stdout.flush()
    time.sleep(30)
elif sys.argv[1:3] == ["auth", "status"]:
    t = os.environ.get("CLAUDE_CODE_OAUTH_TOKEN")
    print(json.dumps({"loggedIn": bool(t), "authMethod": "oauth_token" if t else "none"}))
    sys.exit(0 if t else 1)
"""


def _fake_claude(tmp_path, monkeypatch):
    import os
    exe = tmp_path / "claude"
    exe.write_text(FAKE_CLAUDE)
    exe.chmod(0o755)
    monkeypatch.setenv("PATH", f"{tmp_path}:{os.environ['PATH']}")
    monkeypatch.delenv(agents.CLAUDE_TOKEN_ENV, raising=False)
    monkeypatch.setattr(agents, "CLAUDE_TOKEN", tmp_path / "config" / "claude-token")
    monkeypatch.setattr(agents, "_token_from_file", False)
    return exe


def _login(codes, timeout=20):
    import asyncio
    events = []

    async def gen():
        for c in codes:
            while not events:       # (the owner has the page before they have its code)
                await asyncio.sleep(0.1)
            yield c
        await asyncio.sleep(60)

    async def go():
        ok = await agents._claude_token_login(events.append, codes=gen(), timeout=timeout)
        return ok, await agents.claude_status()

    return (*asyncio.run(go()), events)


def test_claude_token_login_keeps_the_token(tmp_path, monkeypatch):
    import os
    _fake_claude(tmp_path, monkeypatch)
    ok, status, events = _login(["the-code\n"])
    assert ok and status.ready
    kinds = [e.kind for e in events]
    assert kinds == ["url", "code"]
    # (the whole address, though the screen broke its text in two)
    assert events[0].text == "https://claude.com/cai/oauth/authorize?code=true&client_id=x&state=abc"
    token = agents.CLAUDE_TOKEN.read_text().strip()
    assert token == "sk-ant-oat01-" + "Ab1_-" * 20         # (whole, though it came in two pieces)
    assert agents.CLAUDE_TOKEN.stat().st_mode & 0o777 == 0o600
    assert os.environ[agents.CLAUDE_TOKEN_ENV] == token
    assert "logged in until" in status.detail
    assert not any(token in e.text for e in events)         # (never shown)


def test_claude_token_login_hands_on_the_page_the_tool_would_open(tmp_path, monkeypatch):
    _fake_claude(tmp_path, monkeypatch)
    monkeypatch.setenv("FAKE_OPENS_BROWSER", "1")
    ok, status, events = _login(["the-code\n"])
    assert ok and status.ready
    # (the address given to the tool's "browser", not the one on its screen)
    assert [(e.kind, e.text) for e in events][0] == \
        ("url", "https://claude.com/cai/oauth/authorize?code=true&client_id=x&state=auto")
    assert [e.kind for e in events] == ["url", "code"]


def test_claude_token_login_wrong_code(tmp_path, monkeypatch):
    _fake_claude(tmp_path, monkeypatch)
    ok, status, events = _login(["nope\n"])
    assert not ok and not status.ready
    assert events[-1].kind == "error" and "Invalid code" in events[-1].text
    assert not agents.CLAUDE_TOKEN.exists()


def test_claude_token_runs_out_and_is_forgotten(tmp_path, monkeypatch):
    import asyncio, os, time
    _fake_claude(tmp_path, monkeypatch)
    agents._keep_claude_token("sk-ant-oat01-" + "x" * 40)
    assert asyncio.run(agents.claude_status()).ready
    # eleven months old: said
    old = time.time() - 340 * 86400
    os.utime(agents.CLAUDE_TOKEN, (old, old))
    status = asyncio.run(agents.claude_status())
    assert status.ready and "log in again before" in status.detail
    # over a year: not a login any more
    old = time.time() - 366 * 86400
    os.utime(agents.CLAUDE_TOKEN, (old, old))
    status = asyncio.run(agents.claude_status())
    assert not status.ready and "run out" in status.detail
    agents._forget_claude_token()
    assert agents.CLAUDE_TOKEN_ENV not in os.environ
    assert not asyncio.run(agents.claude_status()).ready


def test_claude_token_leaves_the_owners_own(tmp_path, monkeypatch):
    import os
    _fake_claude(tmp_path, monkeypatch)
    monkeypatch.setenv(agents.CLAUDE_TOKEN_ENV, "the-owners")
    agents.CLAUDE_TOKEN.parent.mkdir(parents=True)
    agents.CLAUDE_TOKEN.write_text("kept\n")
    agents.use_claude_token()
    assert os.environ[agents.CLAUDE_TOKEN_ENV] == "the-owners"


def test_a_screen_tool_is_marked_as_one():
    from mobarchy_agent import agents
    line = {"type": "assistant", "message": {"content": [
        {"type": "tool_use", "name": "mcp__mobarchy__screenshot", "input": {}},
        {"type": "tool_use", "name": "mcp__mobarchy__list_events", "input": {}}]}}
    events, _ = agents.parse_claude_stream(json.dumps(line))
    assert [e.screen for e in events if e.kind == "tool"] == [True, False]

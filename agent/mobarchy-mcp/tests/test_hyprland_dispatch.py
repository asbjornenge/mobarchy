"""The Hyprland adapter speaks both dispatcher languages."""
import subprocess

from mobarchy_mcp.compositor import hyprland


def fake_run(replies):
    calls = []

    def run(cmd, **kw):
        calls.append(cmd[1:])
        return subprocess.CompletedProcess(cmd, 0, stdout=replies(cmd[1:]), stderr="")

    return calls, run


def test_classic_answer_is_enough(monkeypatch):
    calls, run = fake_run(lambda args: "ok")
    monkeypatch.setattr(hyprland.subprocess, "run", run)
    hyprland.Hyprland().launch("foot")
    assert calls == [["dispatch", "exec", "foot"]]


def test_falls_back_to_lua(monkeypatch):
    old = "error: dispatch in lua is a shorthand for hl.dispatch(...), your syntax might need to be updated."
    calls, run = fake_run(lambda args: old if args[0] == "dispatch" else "ok")
    monkeypatch.setattr(hyprland.subprocess, "run", run)
    hyprland.Hyprland().close("0xabc")
    assert calls[-1] == ["eval", 'hl.dispatch(hl.dsp.window.close({window="address:0xabc"}))']


def test_lua_string_quotes():
    assert hyprland.lua_string('a"b\\c') == '"a\\"b\\\\c"'

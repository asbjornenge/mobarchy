"""Hyprland adapter, via hyprctl."""

from __future__ import annotations

import json
import subprocess

from . import Compositor, CompositorError, Output, Window


def hyprctl(*args: str, json_out: bool = False) -> object:
    cmd = ["hyprctl", *(["-j"] if json_out else []), *args]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
    if r.returncode != 0:
        raise CompositorError(f"hyprctl {' '.join(args)}: {r.stderr.strip() or r.stdout.strip()}")
    if json_out:
        return json.loads(r.stdout)
    out = r.stdout.strip()
    if out and out != "ok":
        raise CompositorError(f"hyprctl {' '.join(args)}: {out}")
    return out


def dispatch(classic: tuple[str, ...], lua: str) -> None:
    """A dispatcher, in either language: Hyprland 0.57 reads Lua where it read "dispatch name
    args", and says so when given the old form."""
    try:
        hyprctl("dispatch", *classic)
    except CompositorError as e:
        if "hl.dispatch" not in str(e):
            raise
        hyprctl("eval", f"hl.dispatch({lua})")


def lua_string(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


class Hyprland(Compositor):
    name = "hyprland"

    def outputs(self) -> list[Output]:
        return [
            Output(name=m["name"], width=m["width"], height=m["height"], scale=m["scale"], x=m["x"], y=m["y"],
                   transform=m.get("transform", 0))
            for m in hyprctl("monitors", json_out=True)
        ]

    def windows(self) -> list[Window]:
        active = hyprctl("activewindow", json_out=True) or {}
        monitors = {m["id"]: m["name"] for m in hyprctl("monitors", json_out=True)}
        return [
            Window(
                id=c["address"],
                app_id=c["class"],
                title=c["title"],
                focused=c["address"] == active.get("address"),
                x=c["at"][0], y=c["at"][1], width=c["size"][0], height=c["size"][1],
                output=monitors.get(c["monitor"], str(c["monitor"])),
            )
            for c in hyprctl("clients", json_out=True)
            if c.get("mapped", True)
        ]

    def focus(self, window_id: str) -> None:
        window = lua_string(f"address:{window_id}")
        dispatch(("focuswindow", f"address:{window_id}"), f"hl.dsp.focus({{window={window}}})")

    def close(self, window_id: str) -> None:
        window = lua_string(f"address:{window_id}")
        dispatch(("closewindow", f"address:{window_id}"), f"hl.dsp.window.close({{window={window}}})")

    def launch(self, command: str) -> None:
        dispatch(("exec", command), f"hl.dsp.exec_cmd({lua_string(command)})")

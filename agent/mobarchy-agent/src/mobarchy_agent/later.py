"""Tasks the agent sets for itself, later (2026-12-02): "check again in ten minutes whether
the parcel is delivered". When one is due the agent runs it in the chat's conversation, as if
the owner had asked it then, and the answer comes as a notification.

    mobarchy-agent later add MINUTES TASK [--json]   (or --at "2026-12-24T18:00")
    mobarchy-agent later list [--json]
    mobarchy-agent later cancel ID [--json]
    mobarchy-agent later run ID          (its timer's: run the task, notify)
    mobarchy-agent later restore         (at login: the timers again, lost with a restart)

Each is kept in ~/.local/share/mobarchy/agent/later.json, and has a transient systemd user
timer (mobarchy-later-ID). One that came due while the phone was off runs at restore.
The phone asleep wakes for alarms only: a task due then runs when it wakes.
"""
from __future__ import annotations

import asyncio
import json
import os
import secrets
import subprocess
import time
from datetime import datetime
from pathlib import Path

from . import assistant
from .agents import WORKDIR

STORE = WORKDIR / "later.json"
MAX_TASKS = 20
PREAMBLE = ("(A task you set for yourself earlier, now due. Do it, and say the outcome in a sentence or two: "
            "the owner gets your answer as a notification.) ")


class LaterError(RuntimeError):
    pass


def load() -> list[dict]:
    try:
        return json.loads(STORE.read_text())
    except (OSError, ValueError):
        return []


def save(tasks: list[dict]) -> None:
    STORE.parent.mkdir(parents=True, exist_ok=True)
    tmp = STORE.with_suffix(".tmp")
    tmp.write_text(json.dumps(tasks, ensure_ascii=False, indent=1))
    tmp.replace(STORE)


def _unit(task_id: str) -> str:
    return f"mobarchy-later-{task_id}"


def _arm(task: dict) -> None:
    """Its timer: a transient user timer at the time it is due (or now, if past)."""
    when = datetime.fromtimestamp(max(task["at"], time.time() + 2)).strftime("%Y-%m-%d %H:%M:%S")
    program = os.environ.get("MOBARCHY_AGENT_BIN", "mobarchy-agent")
    r = subprocess.run(["systemd-run", "--user", "--quiet", f"--unit={_unit(task['id'])}",
                        f"--on-calendar={when}", "--timer-property=AccuracySec=5s",
                        "--description=Mobarchy: a task the agent set for itself",
                        program, "later", "run", task["id"]],
                       capture_output=True, text=True, timeout=15)
    if r.returncode != 0:
        raise LaterError(f"could not set its timer: {r.stderr.strip()}")


def _disarm(task_id: str) -> None:
    for kind in ("timer", "service"):
        subprocess.run(["systemctl", "--user", "stop", f"{_unit(task_id)}.{kind}"],
                       capture_output=True, timeout=15)


def add(task: str, minutes: float | None = None, at: str | None = None) -> dict:
    task = task.strip()
    if not task:
        raise LaterError("what is to be done later?")
    if at:
        try:
            due = datetime.fromisoformat(at).timestamp()
        except ValueError as e:
            raise LaterError(f"not a time: {at!r} (e.g. 2026-12-24T18:00)") from e
    elif minutes is not None and minutes > 0:
        due = time.time() + minutes * 60
    else:
        raise LaterError("when? minutes from now, or a time")
    if due > time.time() + 366 * 86400:
        raise LaterError("more than a year ahead: put it in the calendar")
    tasks = load()
    if len(tasks) >= MAX_TASKS:
        raise LaterError(f"{MAX_TASKS} tasks are waiting already: cancel one first")
    entry = {"id": secrets.token_hex(4), "at": round(due), "task": task, "made": round(time.time())}
    _arm(entry)
    save(tasks + [entry])
    return describe(entry)


def describe(entry: dict) -> dict:
    return {"id": entry["id"], "task": entry["task"],
            "due": datetime.fromtimestamp(entry["at"]).strftime("%Y-%m-%d %H:%M")}


def listing() -> list[dict]:
    return [describe(t) for t in sorted(load(), key=lambda t: t["at"])]


def cancel(task_id: str) -> dict:
    tasks = load()
    found = [t for t in tasks if t["id"] == task_id]
    if not found:
        raise LaterError(f"no task {task_id!r} (see later list)")
    _disarm(task_id)
    save([t for t in tasks if t["id"] != task_id])
    return describe(found[0])


def restore() -> int:
    """The timers again (a restart loses them); those due meanwhile run now."""
    n = 0
    for t in load():
        try:
            _arm(t)
            n += 1
        except LaterError:
            pass
    return n


def notify(summary: str, body: str) -> None:
    def gv(s: str) -> str:
        return "'" + s.replace("\\", "\\\\").replace("'", "\\'") + "'"
    subprocess.run(["gdbus", "call", "--session", "--dest", "org.freedesktop.Notifications",
                    "--object-path", "/org/freedesktop/Notifications",
                    "--method", "org.freedesktop.Notifications.Notify", assistant.load().name, "uint32 0", "org.mobarchy.Shell",
                    gv(summary), gv(body[:600]), "[]", "{'desktop-entry': <'org.mobarchy.Shell'>}", "int32 -1"],
                   capture_output=True, timeout=10)


def run(task_id: str) -> int:
    """Its time has come: out of the list, run, the answer as a notification."""
    from . import agents
    from .config import Config
    from .runtime import Event
    tasks = load()
    found = [t for t in tasks if t["id"] == task_id]
    if not found:
        return 0        # (cancelled, or run already)
    save([t for t in tasks if t["id"] != task_id])
    entry = found[0]
    texts: list[str] = []
    done = [""]

    def on_event(e: Event) -> None:
        if e.kind == "text":
            texts.append(e.text)
        elif e.kind in ("done", "error") and e.text:
            done[0] = e.text

    asyncio.run(agents.run(PREAMBLE + entry["task"], Config.load(), on_event))
    answer = ("".join(texts).strip() or done[0].strip() or "Done.")
    # Frigg wakes and says it (the shell's org.mobarchy.Frigg Say), and it is a notification
    # too, for when it is not heard
    say(answer)
    notify(entry["task"][:80], answer)
    return 0


def say(text: str) -> bool:
    r = subprocess.run(["busctl", "--user", "call", "org.mobarchy.Shell", "/org/mobarchy/Frigg",
                        "org.mobarchy.Frigg", "Say", "s", text[:600]],
                       capture_output=True, text=True, timeout=15)
    return r.returncode == 0 and r.stdout.strip().endswith("true")

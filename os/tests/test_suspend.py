"""os/rootfs/usr/lib/mobarchy/suspend: the wait for the kernel's wakeup count.

    python3 -m pytest os/tests
"""
import importlib.machinery
import importlib.util
import os
import threading
import time
from pathlib import Path

_path = Path(__file__).parents[1] / "rootfs/usr/lib/mobarchy/suspend"
_loader = importlib.machinery.SourceFileLoader("suspend", str(_path))
s = importlib.util.module_from_spec(importlib.util.spec_from_loader("suspend", _loader))
_loader.exec_module(s)


def test_count_read_when_nothing_is_active(tmp_path):
    f = tmp_path / "wakeup_count"
    f.write_text("1234\n")
    assert s.wakeup_count(lambda: True, f) == "1234"


def held(tmp_path):
    """A wakeup_count that waits, as the kernel's does while a source is active: a FIFO
    with a writer that says nothing."""
    fifo = tmp_path / "wakeup_count"
    os.mkfifo(fifo)
    writer = os.open(fifo, os.O_RDWR)
    return fifo, writer


def test_a_source_that_stays_active_is_not_waited_for_for_ever(tmp_path):
    fifo, writer = held(tmp_path)
    start = time.monotonic()
    assert s.wakeup_count(lambda: True, fifo, wait=1.2) is None
    assert 1.0 <= time.monotonic() - start < 2.5
    os.close(writer)


def test_the_wait_ends_when_sleep_is_no_longer_wanted(tmp_path):
    fifo, writer = held(tmp_path)
    wanted = [True]
    threading.Timer(0.3, lambda: wanted.__setitem__(0, False)).start()
    start = time.monotonic()
    assert s.wakeup_count(lambda: wanted[0], fifo, wait=30) is None
    assert time.monotonic() - start < 1.5
    os.close(writer)


def test_the_count_comes_when_the_source_lets_go(tmp_path):
    fifo, writer = held(tmp_path)
    threading.Timer(0.8, lambda: os.write(writer, b"77\n")).start()
    assert s.wakeup_count(lambda: True, fifo, wait=5) == "77"
    os.close(writer)


def test_a_refused_write_is_made_once(tmp_path, monkeypatch):
    """(a buffered file tried the write again as it was closed: on /sys/power/state, a
    second suspend)"""
    f = tmp_path / "state"
    f.write_text("")
    writes = []

    def refuse(fd, data):
        writes.append(data)
        raise OSError(16, "Device or resource busy")

    monkeypatch.setattr(s.os, "write", refuse)
    try:
        s.write_once(f, "mem\n")
        raised = False
    except OSError:
        raised = True
    assert raised and writes == [b"mem\n"]

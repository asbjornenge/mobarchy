import time

import pytest

from mobarchy_agent import later


@pytest.fixture
def store(tmp_path, monkeypatch):
    monkeypatch.setattr(later, "STORE", tmp_path / "later.json")
    armed, disarmed = [], []
    monkeypatch.setattr(later, "_arm", lambda t: armed.append(t["id"]))
    monkeypatch.setattr(later, "_disarm", lambda i: disarmed.append(i))
    return armed, disarmed


def test_add_list_cancel(store):
    armed, disarmed = store
    t = later.add("check the parcel", minutes=10)
    assert armed == [t["id"]]
    assert [x["id"] for x in later.listing()] == [t["id"]]
    later.cancel(t["id"])
    assert later.listing() == [] and disarmed == [t["id"]]


def test_when_is_needed(store):
    with pytest.raises(later.LaterError):
        later.add("something")
    with pytest.raises(later.LaterError):
        later.add("x", at="tomorrow-ish")


def test_restore_arms_them_all(store):
    armed, _ = store
    later.add("a", minutes=1)
    later.add("b", at=time.strftime("%Y-%m-%dT%H:%M", time.localtime(time.time() + 3600)))
    armed.clear()
    assert later.restore() == 2 and len(armed) == 2


def test_a_cancelled_task_does_not_run(store):
    assert later.run("nope") == 0

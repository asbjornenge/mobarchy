"""os/rootfs/usr/lib/mobarchy/connectivity: what it decides (no network, no modem).

    python3 -m pytest os/tests
"""
import importlib.machinery
import importlib.util
import socket
import struct
from pathlib import Path

_path = Path(__file__).parents[1] / "rootfs/usr/lib/mobarchy/connectivity"
_loader = importlib.machinery.SourceFileLoader("connectivity", str(_path))
c = importlib.util.module_from_spec(importlib.util.spec_from_loader("connectivity", _loader))
_loader.exec_module(c)


def reply(ident, question, answers, rcode=0):
    """A reply to `question` (a dns_query) with answers [(type, data)], names compressed."""
    out = struct.pack(">HHHHHH", ident, 0x8180 | rcode, 1, len(answers), 0, 0) + question[12:]
    for rtype, data in answers:
        out += b"\xc0\x0c" + struct.pack(">HHIH", rtype, 1, 60, len(data)) + data
    return out


def test_dns_round_trip():
    q = c.dns_query("example.org", 1, 0x1234)
    assert q[12:] == b"\x07example\x03org\x00" + struct.pack(">HH", 1, 1)
    r = reply(0x1234, q, [(5, b"\x03www\xc0\x0c"), (1, socket.inet_aton("192.0.2.7")), (1, socket.inet_aton("192.0.2.8"))])
    assert c.dns_answers(r, 1, 0x1234) == ["192.0.2.7", "192.0.2.8"]


def test_dns_ipv6():
    q = c.dns_query("example.org", 28, 7)
    r = reply(7, q, [(28, socket.inet_pton(socket.AF_INET6, "2001:db8::1"))])
    assert c.dns_answers(r, 28, 7) == ["2001:db8::1"]


def test_dns_refuses_what_is_not_an_answer():
    q = c.dns_query("example.org", 1, 1)
    good = reply(1, q, [(1, socket.inet_aton("192.0.2.7"))])
    assert c.dns_answers(good, 1, 2) == []                      # another query's
    assert c.dns_answers(reply(1, q, [], rcode=3), 1, 1) == []  # no such name
    assert c.dns_answers(q, 1, 1) == []                         # a query, not a reply
    assert c.dns_answers(good[:20], 1, 1) == []                 # cut short
    assert c.dns_answers(b"", 1, 1) == []


def test_http_verdict():
    assert c.http_verdict(b"HTTP/1.1 204 No Content\r\nDate: x\r\n") == "ok"
    assert c.http_verdict(b"HTTP/1.1 302 Found\r\nLocation: http://portal.example/\r\n") == "portal"
    assert c.http_verdict(b"HTTP/1.0 200 OK\r\n") == "portal"
    assert c.http_verdict(b"") == "fail"
    assert c.http_verdict(b"SSH-2.0-x\r\n") == "fail"


def test_verdict_of():
    assert c.verdict_of(["fail", "ok"]) == "validated"      # one probe's server away: still works
    assert c.verdict_of(["portal", "fail"]) == "portal"
    assert c.verdict_of(["fail", "fail"]) == "none"


def links(**states):
    metric = {"wlan0": 600, "rmnet1": 1000}
    return {i: {"metric": metric[i], "state": s} for i, s in states.items()}


def test_choose_prefers_what_the_routes_prefer():
    assert c.choose(links(wlan0="validated", rmnet1="validated")) == ("wlan0", False)
    assert c.choose(links(rmnet1="validated")) == ("rmnet1", False)


def test_choose_goes_around_a_link_that_carries_nothing():
    assert c.choose(links(wlan0="none", rmnet1="validated")) == ("rmnet1", True)
    assert c.choose(links(wlan0="portal", rmnet1="validated")) == ("rmnet1", True)


def test_choose_leaves_the_routes_alone_when_nothing_works():
    assert c.choose(links(wlan0="none", rmnet1="none")) == (None, False)
    assert c.choose(links(wlan0="unknown")) == (None, False)
    assert c.choose({}) == (None, False)


def test_recovery_takes_the_steps_one_at_a_time():
    r = c.Recovery()
    assert r.next(0, needed=True, in_call=False) == "context"
    assert r.next(10, needed=True, in_call=False) is None       # given time to show
    assert r.next(20, needed=True, in_call=False) == "attach"
    assert r.next(59, needed=True, in_call=False) is None
    assert r.next(60, needed=True, in_call=False) == "radio"
    assert r.next(119, needed=True, in_call=False) is None
    assert r.next(120, needed=True, in_call=False) is None      # all tried: rests
    assert r.next(120 + 299, needed=True, in_call=False) is None
    assert r.next(120 + 300, needed=True, in_call=False) == "context"


def test_recovery_leaves_the_radio_alone_under_a_call_or_with_another_way_out():
    for needed, in_call in ((True, True), (False, False)):
        r = c.Recovery()
        assert r.next(0, needed, in_call) == "context"
        assert r.next(20, needed, in_call) == "attach"
        assert r.next(60, needed, in_call) is None
        assert r.step == 0 and r.due == 60 + 300


def test_recovery_rests_longer_each_time_and_starts_over_when_it_works():
    r = c.Recovery()
    at, rests = 0.0, []
    for _ in range(5):
        while r.next(at, needed=True, in_call=False):
            at = r.due
        rests.append(r.due - at)
        at = r.due
    assert rests == [300, 600, 1200, 1800, 1800]
    r.reset()
    assert r.next(at, needed=True, in_call=False) == "context"


def test_link_routes_leaves_the_override_out():
    routes = [{"family": "-4", "dev": "wlan0", "gateway": "192.0.2.1", "metric": 600},
              {"family": "-4", "dev": "rmnet1", "gateway": "", "metric": 1000},
              {"family": "-4", "dev": "rmnet1", "gateway": "", "metric": c.OVERRIDE_METRIC},
              {"family": "-6", "dev": "wlan0", "gateway": "fe80::1", "metric": 1024}]
    assert c.link_routes(routes) == {"wlan0": 600, "rmnet1": 1000}


def kinds(**states):
    kind = {"wlan0": "wifi", "rmnet1": "mobile"}
    return {i: {"state": s, "kind": kind[i]} for i, s in states.items()}


def test_mobile_data_is_wanted_when_nothing_else_works():
    assert c.mobile_wanted({}, None, 100) == (None, True)
    assert c.mobile_wanted(kinds(rmnet1="validated"), None, 100) == (None, True)
    assert c.mobile_wanted(kinds(wlan0="none", rmnet1="validated"), 50, 100) == (None, True)
    assert c.mobile_wanted(kinds(wlan0="portal"), 50, 100) == (None, True)
    assert c.mobile_wanted(kinds(wlan0="unknown"), None, 100) == (None, True)


def test_mobile_data_is_let_go_once_wifi_has_worked_for_a_while():
    links = kinds(wlan0="validated", rmnet1="validated")
    assert c.mobile_wanted(links, None, 100) == (100, True)
    assert c.mobile_wanted(links, 100, 100 + c.CALM - 1) == (100, True)
    assert c.mobile_wanted(links, 100, 100 + c.CALM) == (100, False)
    assert c.mobile_wanted(kinds(wlan0="validated"), 100, 500) == (100, False)


def test_an_address_gone_for_a_while_is_lost_once():
    a = c.Addresses()
    a.follow({"192.0.2.1", "192.0.2.2"}, 0)
    a.follow({"192.0.2.1"}, 100)
    assert a.lost(100 + c.GONE - 1) == []
    assert a.lost(100 + c.GONE) == ["192.0.2.2"]
    assert a.lost(1000) == []


def test_an_address_that_comes_back_is_not_lost():
    a = c.Addresses()
    a.follow({"192.0.2.1"}, 0)
    a.follow(set(), 100)
    a.follow({"192.0.2.1"}, 105)
    assert a.lost(200) == []

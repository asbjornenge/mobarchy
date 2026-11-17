"""os/rootfs/usr/lib/mobarchy/mobile-data: what it sets for an MMS context (no modem, no
network: the commands it would run).

    python3 -m pytest os/tests
"""
import importlib.machinery
import importlib.util
from pathlib import Path

import pytest

gi = pytest.importorskip("gi")

_path = Path(__file__).parents[1] / "rootfs/usr/lib/mobarchy/mobile-data"
_loader = importlib.machinery.SourceFileLoader("mobile_data", str(_path))
m = importlib.util.module_from_spec(importlib.util.spec_from_loader("mobile_data", _loader))
_loader.exec_module(m)


def test_host_of():
    assert m.host_of("http://mmsc") == "mmsc"
    assert m.host_of("mms-proxy.example.net:8080") == "mms-proxy.example.net"
    assert m.host_of("http://mmsc.example.net:8002/servlets/mms") == "mmsc.example.net"
    assert m.host_of("192.0.2.11:8080") == "192.0.2.11"
    assert m.host_of("[2001:db8::1]:8080") == "2001:db8::1"
    assert m.host_of("") == ""


@pytest.fixture
def ran(monkeypatch, tmp_path):
    cmds = []
    monkeypatch.setattr(m, "run", lambda *cmd: cmds.append(" ".join(cmd)) or True)
    monkeypatch.setattr(m, "log", lambda msg: None)
    # (the interface's index: 7)
    real = m.Path
    monkeypatch.setattr(m, "Path", lambda p: tmp_path / "ifindex" if str(p).endswith("/ifindex") else real(p))
    (tmp_path / "ifindex").write_text("7\n")
    return cmds


CONTEXT = {
    "Type": "mms", "MessageProxy": "mms-proxy.example.net:8080", "MessageCenter": "http://mmsc",
    "Settings": {"Interface": "rmnet1", "Method": "static", "Address": "10.0.0.72", "Netmask": "255.255.255.0",
                 "Gateway": "0.0.0.0", "DomainNameServers": ["192.0.2.4", "192.0.2.198"]},
}


def test_mms_context_gets_a_way_out_of_its_own_and_its_names(ran):
    link = m.MmsLink("rmnet1")
    link.set(CONTEXT)
    assert ran == [
        "ip link set rmnet1 up",
        "ip -4 addr replace 10.0.0.72/32 dev rmnet1",
        "ip -4 route replace default dev rmnet1 table 2007",
        "ip -4 rule add from 10.0.0.72 lookup 2007 pref 2000",
        "ip -4 rule add oif rmnet1 lookup 2007 pref 2000",
        "resolvectl dns rmnet1 192.0.2.4 192.0.2.198",
        "resolvectl default-route rmnet1 false",
        # (the single-label centre is the proxy's to find; both are asked there)
        "resolvectl domain rmnet1 ~mms-proxy.example.net ~mmsc",
    ]
    ran.clear()
    link.clear()
    assert ran == [
        "ip -4 rule del from 10.0.0.72 lookup 2007 pref 2000",
        "ip -4 rule del oif rmnet1 lookup 2007 pref 2000",
        "ip -4 route flush table 2007",
        "resolvectl revert rmnet1",
    ]


def test_mms_context_with_a_gateway_and_a_proxy_by_address(ran):
    p = {**CONTEXT, "MessageProxy": "192.0.2.11:8080", "MessageCenter": "http://192.0.2.12/mms",
         "Settings": {**CONTEXT["Settings"], "Gateway": "10.0.0.1"}}
    m.MmsLink("rmnet1").set(p)
    assert "ip -4 route replace 10.0.0.1 dev rmnet1 table 2007" in ran
    assert "ip -4 route replace default via 10.0.0.1 dev rmnet1 table 2007" in ran
    assert not any(c.startswith("resolvectl") for c in ran)     # (no names to ask for)


def test_mms_context_set_again_does_not_pile_up_rules(ran):
    link = m.MmsLink("rmnet1")
    link.set(CONTEXT)
    link.set(CONTEXT)
    assert ran.count("ip -4 rule add from 10.0.0.72 lookup 2007 pref 2000") == 2
    assert ran.count("ip -4 rule del from 10.0.0.72 lookup 2007 pref 2000") == 1


def test_modem_follows_an_mms_context_up_and_down(ran):
    modem = m.Modem.__new__(m.Modem)
    modem.mms = {}
    modem.mms_follow("/ril_0/context2", CONTEXT)
    assert list(modem.mms) == ["/ril_0/context2"]
    ran.clear()
    modem.mms_follow("/ril_0/context2", {**CONTEXT, "Settings": {}})
    assert modem.mms == {} and "resolvectl revert rmnet1" in ran


# --- kept attached -----------------------------------------------------------------------

class _Clock:
    def __init__(self):
        self.now = 1000.0

    def monotonic(self):
        return self.now


@pytest.fixture
def modem(monkeypatch, tmp_path):
    """A modem as oFono would describe it (state: what it says), a clock, and the AT port's
    answers; what was asked there is in `sent`."""
    mo = m.Modem.__new__(m.Modem)
    mo.path, mo.idle_since, mo.asked, mo.ask_at = "/ril_0", 0.0, 0, 0.0
    mo.state = {"online": True, "present": True, "pin": "none", "status": "unregistered", "cgatt": "0"}
    mo.sent = []

    def props(path, iface):
        st = mo.state
        if iface == "org.ofono.Modem":
            return {"Online": st["online"], "Interfaces": ["org.ofono.SimManager", "org.ofono.NetworkRegistration"]}
        if iface == "org.ofono.SimManager":
            return {"Present": st["present"], "PinRequired": st["pin"]}
        return {"Status": st["status"]}

    def at(port, command, wait=5.0):
        mo.sent.append(command)
        if command == "AT+CGATT?":
            return f"+CGATT:{mo.state['cgatt']}"
        mo.state["cgatt"] = "1"
        return "OK"

    mo.props = props
    clock = _Clock()
    port = tmp_path / "at"
    port.write_text("")
    monkeypatch.setattr(m, "at", at)
    monkeypatch.setattr(m, "at_port", lambda: str(port))
    monkeypatch.setattr(m, "time", clock)
    monkeypatch.setattr(m, "log", lambda msg: None)
    mo.clock = clock
    return mo


def test_a_modem_left_unattached_is_asked_after_a_while(modem):
    modem.keep_attached()
    modem.clock.now += 10
    modem.keep_attached()
    assert modem.sent == []                     # (not yet: it may still find a network itself)
    modem.clock.now += 11
    modem.keep_attached()
    assert modem.sent == ["AT+CGATT?", "AT+CGATT=1"]
    # registered: nothing more, and the next spell starts anew
    modem.state["status"] = "registered"
    modem.clock.now += 100
    modem.keep_attached()
    assert modem.sent == ["AT+CGATT?", "AT+CGATT=1"] and modem.asked == 0


def test_not_asked_while_it_cannot_register_or_is_at_it(modem):
    for change in ({"online": False}, {"pin": "pin"}, {"present": False}, {"status": "searching"}, {"status": "denied"}):
        modem.state.update({"online": True, "present": True, "pin": "none", "status": "unregistered"})
        modem.state.update(change)
        modem.idle_since = 0.0
        for _ in range(6):
            modem.clock.now += 10
            modem.keep_attached()
        assert modem.sent == [], change


def test_asked_again_only_later_and_not_for_ever(modem):
    modem.at_answers = None
    real = m.at

    def stubborn(port, command, wait=5.0):
        modem.sent.append(command)
        return "+CGATT:0" if command == "AT+CGATT?" else "OK"      # (says OK, stays unattached)

    m.at = stubborn
    try:
        for _ in range(400):
            modem.clock.now += 10
            modem.keep_attached()
    finally:
        m.at = real
    asks = modem.sent.count("AT+CGATT=1")
    assert asks == len(m.ATTACH_AGAIN_S) + 1


def test_an_attached_modem_without_a_network_is_left_alone(modem):
    modem.state["cgatt"] = "1"
    for _ in range(5):
        modem.clock.now += 10
        modem.keep_attached()
    assert "AT+CGATT=1" not in modem.sent

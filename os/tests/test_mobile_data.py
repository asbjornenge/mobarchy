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

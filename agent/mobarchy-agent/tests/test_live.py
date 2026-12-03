from mobarchy_agent import live


def test_agent_config_has_the_tool_and_a_spoken_prompt(monkeypatch):
    monkeypatch.setenv("MOBARCHY_TALK_LANGUAGE", "no")
    monkeypatch.setenv("MOBARCHY_TALK_VOICE", "v1")
    c = live.agent_config("tool_1")["conversation_config"]
    assert c["agent"]["prompt"]["tool_ids"] == ["tool_1"]
    assert c["agent"]["language"] == "no"
    assert c["tts"]["voice_id"] == "v1"
    assert "phone" in c["agent"]["prompt"]["prompt"]


def test_the_tool_waits_for_the_answer():
    t = live.tool_config()
    assert t["name"] == live.TOOL and t["type"] == "client" and t["expects_response"]
    assert t["parameters"]["required"] == ["request"]


def test_token_without_an_agent_says_so(tmp_path, monkeypatch):
    monkeypatch.setattr(live, "STATE", tmp_path / "none.json")
    try:
        live.token()
    except live.LiveError as e:
        assert "setup" in str(e)
    else:
        raise AssertionError("no error")


def test_a_network_that_is_not_there_is_tried_again(monkeypatch):
    import urllib.error
    calls = []

    def fail(*a, **k):
        calls.append(1)
        raise urllib.error.URLError("Temporary failure in name resolution")
    monkeypatch.setattr(live, "_key", lambda: "k")
    monkeypatch.setattr(live.urllib.request, "urlopen", fail)
    monkeypatch.setattr(live.time, "sleep", lambda s: None)
    try:
        live._api("GET", "/x")
    except live.LiveError as e:
        assert "network" in str(e)
    assert len(calls) == 3


def test_context_is_the_last_said():
    class T:
        def __init__(self, role, text):
            self.role, self.text = role, text

    class C:
        turns = [T("user", "hei"), T("tool", "x"), T("assistant", "hallo"), T("user", "")]
    text = live.context(C())
    assert "Eieren: hei" in text and "hallo" in text and "x" not in text.split("\n", 1)[1]


def test_no_context_without_turns():
    class C:
        turns = []
    assert live.context(C()) == ""

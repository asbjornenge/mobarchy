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

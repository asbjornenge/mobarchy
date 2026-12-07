from mobarchy_agent import assistant


def test_defaults_without_a_file(tmp_path, monkeypatch):
    monkeypatch.setenv("LANG", "nb_NO.UTF-8")
    a = assistant.load(tmp_path / "missing.ini")
    assert (a.name, a.voice, a.language) == ("Frigg", "phone", "nb")
    assert a.wake_phrase == "Hei Frigg"
    assert a.wake_model == "hei_frigg.onnx"


def test_the_owners_choices(tmp_path, monkeypatch):
    monkeypatch.setenv("LANG", "nb_NO.UTF-8")
    p = tmp_path / "assistant.ini"
    p.write_text("[assistant]\nname = Åsa Lind\nvoice = elevenlabs\nlanguage = en\n")
    a = assistant.load(p)
    assert (a.name, a.voice, a.language, a.language_name) == ("Åsa Lind", "elevenlabs", "en", "English")
    assert a.wake_phrase == "Hey Åsa Lind"
    assert a.wake_model == "hei_åsa_lind.onnx" or a.wake_model.startswith("hei_")


def test_nonsense_falls_back(tmp_path, monkeypatch):
    monkeypatch.setenv("LANG", "C")
    p = tmp_path / "assistant.ini"
    p.write_text("[assistant]\nname =   \nvoice = martian\nlanguage = klingon\n")
    a = assistant.load(p)
    assert (a.name, a.voice, a.language) == ("Frigg", "phone", "en")

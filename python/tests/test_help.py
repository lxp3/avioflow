import inspect
import pydoc

import pytest

import avioflow as af


def test_public_names_and_docs():
    assert {name for name in dir(af) if not name.startswith("_")} == set(af.__all__)
    for name in af.__all__:
        obj = getattr(af, name)
        assert obj.__doc__, name
        if inspect.isclass(obj):
            for member in vars(obj):
                if not member.startswith("_"):
                    assert inspect.getdoc(getattr(obj, member)), f"{name}.{member}"


def test_interactive_help():
    for func, keyword, example in [
        (af.convert_audio, "input_rate", "af.convert_audio("),
        (af.transcode_audio, "bit_rate", "af.transcode_audio("),
        (af.replace_audio, "stream_index", "af.replace_audio("),
    ]:
        signature = inspect.signature(func)
        assert keyword in signature.parameters
        assert "options" not in signature.parameters
        text = pydoc.plain(pydoc.render_doc(func))
        assert "示例" in text and example in text
        assert "sample_rate" in text and "channels" in text


def test_log_level(capfd):
    def invalid_output():
        with pytest.raises(af.Error):
            af.AudioEncoder("invalid.unknown")
        return capfd.readouterr().err

    assert not invalid_output()
    try:
        for level in ("warning", 16):
            af.set_log_level(level)
            assert invalid_output()
        with pytest.raises(ValueError):
            af.set_log_level("unknown")
    finally:
        af.set_log_level()
    assert not invalid_output()

import gc
import io
import sys
from pathlib import Path

import numpy as np
import pytest
import avioflow as av

WAV = Path(__file__).resolve().parents[2] / "public/wavs/zh-s16.wav"


@pytest.mark.parametrize("dtype", [np.uint8, np.int16, np.int32, np.int64, np.float32, np.float64])
def test_load(dtype):
    frame = av.load_audio(WAV, dtype=dtype, sample_rate=8000, channels=2, start=.1, stop=.3)
    samples = frame.samples
    del frame
    gc.collect()
    assert samples.shape == (1600, 2)
    assert samples.dtype == dtype and samples.base is not None
    assert np.isfinite(samples).all()


def test_native_memory():
    before = av.stats()
    audio = av.load_audio(WAV)
    assert av.stats()["conversion_calls"] == before["conversion_calls"]
    assert audio.samples.dtype == np.int16
    assert audio.sample_rate == 16000 and audio.channels == 1
    for source in (WAV.read_bytes(), io.BytesIO(WAV.read_bytes()), memoryview(WAV.read_bytes())):
        np.testing.assert_array_equal(av.load_audio(source).samples, audio.samples)
    assert av.probe(WAV)["streams"][0]["codec"] == "pcm_s16le"
    assert "wav" in av.capabilities("muxers")


def test_errors():
    with pytest.raises(TypeError):
        av.load_audio(WAV, dtype="uint16")
    with pytest.raises(av.Error):
        av.load_audio(b"not audio")
    with pytest.raises(av.Error):
        av.AudioCapture.system(frame_ms=0)
    if sys.platform.startswith("linux"):
        with pytest.raises(av.Error, match="Windows or macOS"):
            av.AudioCapture.system()

@pytest.mark.parametrize("filename", ["TownTheme.mp3", "zh.aac", "zh.flac", "zh-f32.wav"])
def test_formats(filename):
    decoder = av.AudioDecoder(WAV.with_name(filename), dtype=np.float32)
    frame = decoder.read()
    assert frame.frames > 0 and frame.samples.dtype == np.float32
    assert np.isfinite(frame.samples).all()

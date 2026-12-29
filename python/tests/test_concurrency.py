from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier

import numpy as np
import pytest

import avioflow as af

WAV = Path(__file__).resolve().parents[2] / "public/wavs/zh-s16.wav"


def race(operation):
    """The busy error requires Python to run during another native call."""
    barrier = Barrier(2, timeout=15)

    def run(_):
        barrier.wait()
        try:
            operation()
        except RuntimeError as error:
            assert "busy" in str(error)
            return False
        return True

    with ThreadPoolExecutor(2) as pool:
        return sum(pool.map(run, range(2)))


def test_read_all_releases_gil():
    with af.AudioEncoder(container="flac") as encoder:
        audio = af.load_audio(WAV)
        for _ in range(24):
            encoder.write(audio)
    decoder = af.AudioDecoder(encoder.bytes())
    for _ in range(4):
        if race(decoder.read_all) == 1:
            break
        decoder.seek(0)
    else:
        pytest.fail("read_all did not allow concurrent Python execution")
    with pytest.raises(af.Error):
        decoder.seek(-1)
    decoder.seek(0)
    assert decoder.read_all(0.1).frames == 1600


@pytest.mark.parametrize("kind", ["encoder", "converter"])
def test_processing_releases_gil(kind):
    pcm = np.zeros(1_600_000, dtype=np.int16)
    for _ in range(4):
        if kind == "encoder":
            with af.AudioEncoder(container="flac") as encoder:
                calls = race(lambda: encoder.write(pcm, 16000))
            if calls == 1:
                assert af.load_audio(encoder.bytes()).frames == len(pcm)
                return
        else:
            converter = af.AudioConverter(sample_rate=48000)
            if race(lambda: converter.process(pcm, 16000)) == 1:
                converter.finish()
                return
    pytest.fail(f"{kind} did not allow concurrent Python execution")


def test_independent_instances():
    data = WAV.read_bytes()
    barrier = Barrier(4, timeout=15)

    def run(i):
        barrier.wait()
        with af.AudioEncoder() as encoder:
            decoder = af.AudioDecoder(data if i % 2 else WAV)
            converter = af.AudioConverter(sample_rate=8000)
            for frame in decoder:
                encoder.write(converter.process(frame))
            tail = converter.finish()
            if tail is not None:
                encoder.write(tail)
        return af.load_audio(encoder.bytes()).samples

    with ThreadPoolExecutor(4) as pool:
        outputs = list(pool.map(run, range(4)))
    for output in outputs:
        np.testing.assert_array_equal(output, outputs[0])
    assert len(outputs[0]) == 44736


def test_error_isolation_and_buffer_lifetime():
    barrier = Barrier(4, timeout=15)

    def run(i):
        barrier.wait()
        key = f"invalid_key_{i}"
        with pytest.raises(af.Error, match=key):
            af.AudioEncoder(codec_options={key: "1"})
        return af.AudioDecoder(WAV).read().samples

    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(run, range(4)))
    for samples in results[1:]:
        np.testing.assert_array_equal(samples, results[0])
        assert not np.shares_memory(samples, results[0])

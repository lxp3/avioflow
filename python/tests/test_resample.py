import numpy as np
import pytest
import avioflow as av


def test_convert():
    samples = np.arange(4800, dtype=np.int16)
    expected = av.convert_audio(samples, 48000, sample_rate=16000, dtype="float32")
    assert expected.frames == 1600
    c = av.AudioConverter(sample_rate=16000, dtype=np.float32)
    blocks = [c.process(chunk, 48000).samples for chunk in np.split(samples, 100)]
    while True:
        tail = c.finish()
        if tail is None:
            break
        blocks.append(tail.samples)
    np.testing.assert_allclose(np.concatenate(blocks), expected.samples, atol=1e-6)
    np.testing.assert_array_equal(av.convert_audio(samples[::2], 8000).samples[:, 0], samples[::2])


def test_bad_input():
    with pytest.raises(ValueError):
        av.convert_audio(np.zeros((3, 1, 1)), 16000)
    with pytest.raises(TypeError):
        av.convert_audio(np.ones(10, dtype=">i2"), 16000)

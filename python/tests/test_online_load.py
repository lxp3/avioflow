import numpy as np
import pytest
import avioflow as av


def test_chunked_pcm():
    dec = av.AudioDecoder.stream(input_format="s16le", input_sample_rate=8000, input_channels=1)
    src = np.arange(5000, dtype="<i2")
    data = src.tobytes()
    chunks = []
    for i in range(0, len(data), 513):
        dec.feed(data[i:i+513])
        with pytest.raises(BlockingIOError):
            while True:
                frame = dec.read()
                assert frame is not None
                chunks.append(frame.samples)
    dec.finish_input()
    chunks.extend(frame.samples for frame in dec)
    np.testing.assert_array_equal(np.concatenate(chunks).ravel(), src)
    assert dec.read() is None


def test_encoded_stream():
    with av.AudioEncoder() as encoder:
        encoder.write(np.zeros(2000, dtype=np.int16), 16000)
    decoder = av.AudioDecoder.stream(input_format="wav")
    decoder.feed(encoder.bytes())
    decoder.finish_input()
    assert sum(frame.frames for frame in decoder) == 2000

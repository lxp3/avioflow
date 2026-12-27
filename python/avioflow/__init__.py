"""Audio samples use (frames, channels) in native byte order."""
import os as _os
from importlib.metadata import version as _version
from typing import NamedTuple, Optional

import numpy as np

from . import _avioflow as _native
from ._avioflow import Error, devices, set_log_level, stats

__version__ = _version("avioflow")
__all__ = [
    "Audio", "AudioCapture", "AudioConverter", "AudioDecoder", "AudioEncoder",
    "Error", "load_audio", "save_audio", "convert_audio", "transcode_audio",
    "probe", "extract_audio", "replace_audio", "append_audio", "capabilities",
    "devices", "stats", "set_log_level",
]


class Audio(NamedTuple):
    samples: np.ndarray
    sample_rate: int

    @property
    def frames(self) -> int:
        return self.samples.shape[0]

    @property
    def channels(self) -> int:
        return 1 if self.samples.ndim == 1 else self.samples.shape[1]


def _path(path):
    name = _os.fsdecode(path)
    if "\0" in name:
        raise ValueError("embedded null character in path")
    return name


def _decode(*, dtype=None, sample_rate=0, channels=0, input_format="",
            input_sample_rate=0, input_channels=0, stream_index=None):
    return _native.DecodeOptions(_native.Format(dtype, sample_rate, channels),
                                 input_format, input_sample_rate, input_channels, stream_index)


def _encode(*, codec="", container="", bit_rate=0, overwrite=False, stream_index=None,
            dtype=None, sample_rate=0, channels=0):
    return _native.EncodeOptions(codec, container, bit_rate, overwrite, stream_index,
                                 _native.Format(dtype, sample_rate, channels))


def _pcm(audio, rate):
    if isinstance(audio, Audio):
        if rate is not None:
            raise ValueError("Audio already contains a sample rate")
        audio, rate = audio
    if not isinstance(audio, np.ndarray) or rate is None:
        raise TypeError("expected Audio or a NumPy array and its sample rate")
    return np.require(audio, requirements=["C", "A"]), rate


def _bytes(source):
    return source.getbuffer() if hasattr(source, "getbuffer") else source


def _decoder(source, options):
    if isinstance(source, (str, _os.PathLike)):
        return _native.Decoder(_path(source), options)
    return _native.Decoder.memory(_bytes(source), options)


def load_audio(source, *, dtype=None, sample_rate=0, channels=0,
               start=0., stop=0., stream_index=None, **options) -> Audio:
    """Read a path or encoded bytes. start and stop are in seconds."""
    options.update(dtype=dtype, sample_rate=sample_rate, channels=channels,
                   stream_index=stream_index)
    if isinstance(source, (str, _os.PathLike)):
        return Audio(*_native.load(_path(source), _decode(**options), start, stop))
    decoder = AudioDecoder(source, **options)
    if start:
        decoder.seek(start)
    return decoder.read_all(stop)


def convert_audio(audio, input_rate=None, *, dtype=None, sample_rate=0, channels=0) -> Audio:
    target = _native.Format(dtype, sample_rate, channels)
    return Audio(*_native.convert(*_pcm(audio, input_rate), target))


def save_audio(path, audio, input_rate=None, **options) -> None:
    with AudioEncoder(path, **options) as encoder:
        encoder.write(audio, input_rate)


def probe(source) -> dict:
    if isinstance(source, (str, _os.PathLike)):
        return _native.probe(_path(source))
    return AudioDecoder(source).info()


def transcode_audio(source, output, **options) -> None:
    _native.transcode_audio(_path(source), _path(output), _encode(**options))


def extract_audio(source, output, **options) -> None:
    _native.extract_audio(_path(source), _path(output), _encode(**options))


def replace_audio(video, audio, output, **options) -> None:
    _native.replace_audio(_path(video), _path(audio), _path(output), _encode(**options))


def append_audio(video, audio, output, **options) -> None:
    _native.append_audio(_path(video), _path(audio), _path(output), _encode(**options))


def capabilities(kind: str) -> dict:
    return _native.capabilities(("decoders", "encoders", "demuxers", "muxers").index(kind))


class AudioDecoder:
    def __init__(self, source, **options):
        self._decoder = _decoder(source, _decode(**options))

    @classmethod
    def stream(cls, **options):
        obj = cls.__new__(cls)
        obj._decoder = _native.Decoder.stream(_decode(**options))
        return obj

    @classmethod
    def device(cls, backend: str, name: str, **options):
        obj = cls.__new__(cls)
        obj._decoder = _native.Decoder.device(backend, name, _decode(**options))
        return obj

    def feed(self, data) -> None:
        self._decoder.feed(_bytes(data))

    def finish_input(self) -> None:
        self._decoder.finish_input()

    def info(self) -> dict:
        return self._decoder.info()

    def seek(self, seconds: float) -> None:
        self._decoder.seek(seconds)

    def read_all(self, stop: float = 0.) -> Audio:
        return Audio(*self._decoder.read_all(stop))

    def read(self) -> Optional[Audio]:
        """Return None at EOF. Raise BlockingIOError if the stream needs input."""
        result = self._decoder.read()
        if result is ...:
            raise BlockingIOError("decoder needs more input")
        return None if result is None else Audio(*result)

    def __iter__(self):
        while True:
            frame = self.read()
            if frame is None:
                break
            yield frame


class AudioConverter:
    def __init__(self, *, dtype=None, sample_rate=0, channels=0):
        self._converter = _native.Converter(_native.Format(dtype, sample_rate, channels))

    def process(self, audio, input_rate=None) -> Audio:
        return Audio(*self._converter.process(*_pcm(audio, input_rate)))

    def finish(self) -> Optional[Audio]:
        result = self._converter.finish()
        return None if result is None else Audio(*result)


class AudioEncoder:
    def __init__(self, path=None, **options):
        self._encoder = _native.Encoder(None if path is None else _path(path), _encode(**options))

    def write(self, audio, input_rate=None) -> None:
        self._encoder.write(*_pcm(audio, input_rate))

    def finish(self) -> None:
        self._encoder.finish()

    def bytes(self) -> bytes:
        return self._encoder.bytes()

    def __enter__(self):
        return self

    def __exit__(self, exc_type, *_):
        if exc_type is None:
            self.finish()


class AudioCapture:
    def __init__(self, *, microphone=False, device_id=None, dtype=np.float32,
                 sample_rate=16000, channels=1, frame_ms=20, buffer_ms=500):
        self._capture = _native.Capture(microphone, device_id,
                                        _native.Format(dtype, sample_rate, channels),
                                        frame_ms, buffer_ms)

    @classmethod
    def system(cls, **options):
        return cls(**options)

    @classmethod
    def microphone(cls, **options):
        return cls(microphone=True, **options)

    @classmethod
    def device(cls, device_id: str, **options):
        return cls(device_id=device_id, **options)

    @staticmethod
    def devices() -> list:
        return _native.Capture.devices()

    def read(self) -> Optional[Audio]:
        result = self._capture.read()
        return None if result is None else Audio(*result)

    def info(self) -> dict:
        return self._capture.info()

    def stop(self) -> None:
        self._capture.stop()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.stop()

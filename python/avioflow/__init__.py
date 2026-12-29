"""音频读写、格式转换、音轨编辑和实时采集。

用 import avioflow as af 导入。help(af.load_audio) 查看文件和内存读取方法，
help(af.convert_audio) 查看 PCM 转换方法，help(af.AudioCapture) 查看采集示例。
"""

import os as _os
import typing as _typing
from importlib.metadata import version as _version

import numpy as _np

from . import _avioflow as _native
from ._avioflow import Error

Error.__doc__ = "媒体输入输出、编解码或设备采集失败时抛出的异常。"

__version__ = _version("avioflow")
__all__ = [
    "Audio",
    "AudioCapture",
    "AudioConverter",
    "AudioDecoder",
    "AudioEncoder",
    "Error",
    "append_audio",
    "capabilities",
    "convert_audio",
    "devices",
    "extract_audio",
    "load_audio",
    "probe",
    "replace_audio",
    "save_audio",
    "set_log_level",
    "stats",
    "transcode_audio",
]


class Audio(_typing.NamedTuple):
    """PCM 采样数组 samples 和采样率 sample_rate（Hz），可解包为 samples, rate。

    解码输出形状为 (frames, channels)。构造单声道 Audio 时也可传入一维数组。
    """

    samples: _np.ndarray
    sample_rate: int

    @property
    def frames(self) -> int:
        """每个声道的采样点数。"""
        return self.samples.shape[0]

    @property
    def channels(self) -> int:
        """声道数。"""
        return 1 if self.samples.ndim == 1 else self.samples.shape[1]


def _path(path):
    name = _os.fsdecode(path)
    if "\0" in name:
        raise ValueError("embedded null character in path")
    return name


def _decode(*, dtype=None, sample_rate=0, channels=0, input_format="", input_sample_rate=0,
            input_channels=0, stream_index=None):
    return _native.DecodeOptions(
        _native.Format(dtype, sample_rate, channels),
        input_format,
        input_sample_rate,
        input_channels,
        stream_index,
    )


def _encode(*, codec="", container="", bit_rate=0, overwrite=False,
            stream_index=None, dtype=None, sample_rate=0, channels=0,
            compression_level=None, codec_options=None):
    return _native.EncodeOptions(
        codec,
        container,
        bit_rate,
        overwrite,
        stream_index,
        _native.Format(dtype, sample_rate, channels),
        compression_level,
        {} if codec_options is None else codec_options,
    )


def _pcm(audio, rate):
    if isinstance(audio, Audio):
        if rate is not None:
            raise ValueError("Audio already contains a sample rate")
        audio, rate = audio
    if not isinstance(audio, _np.ndarray) or rate is None:
        raise TypeError("expected Audio or a NumPy array and its sample rate")
    return _np.require(audio, requirements=["C", "A"]), rate


def _bytes(source):
    return source.getbuffer() if hasattr(source, "getbuffer") else source


def _decoder(source, options):
    if isinstance(source, (str, _os.PathLike)):
        return _native.Decoder(_path(source), options)
    return _native.Decoder.memory(_bytes(source), options)


def load_audio(source, *, dtype=None, sample_rate=0, channels=0, start=0.0, stop=0.0,
               stream_index=None, input_format="", input_sample_rate=0,
               input_channels=0) -> Audio:
    """从文件路径、编码字节或 BytesIO 读取音频，返回 Audio。

    start 和 stop 以秒为单位，读取区间为 [start, stop)，stop=0 表示读到末尾。
    dtype 默认保留解码类型，sample_rate（Hz）和 channels 为 0 时沿用源值。
    stream_index 指定文件中的绝对流索引，默认由 FFmpeg 选择音轨。
    裸 PCM 需指定 input_format（如 "s16le"）、input_sample_rate 和 input_channels。

    示例
        clip = af.load_audio("input.wav", start=1, stop=3, dtype="int16")
        samples, rate = clip
    """
    options = _decode(dtype=dtype, sample_rate=sample_rate, channels=channels,
                      stream_index=stream_index, input_format=input_format,
                      input_sample_rate=input_sample_rate, input_channels=input_channels)
    if isinstance(source, (str, _os.PathLike)):
        return Audio(*_native.load(_path(source), options, start, stop))
    decoder = _decoder(source, options)
    if start:
        decoder.seek(start)
    return Audio(*decoder.read_all(stop))


def convert_audio(audio, input_rate=None, *, dtype=None, sample_rate=0, channels=0) -> Audio:
    """转换 PCM 采样类型、采样率或声道数，返回 Audio。

    audio 可以是 Audio 或 NumPy 数组。传入数组时需用 input_rate 指定原采样率（Hz）。
    数组形状为 (frames, channels)，单声道也可用一维数组。
    dtype 可选 uint8、int16、int32、int64、float32、float64，默认保留输入类型。
    sample_rate 是目标采样率（Hz），channels 是目标声道数，0 表示保留原值。

    示例
        audio = af.load_audio("input.wav")
        mono = af.convert_audio(audio, sample_rate=16000, channels=1, dtype="float32")
        pcm = af.convert_audio(mono.samples, mono.sample_rate, dtype="int16")
    """
    target = _native.Format(dtype, sample_rate, channels)
    return Audio(*_native.convert(*_pcm(audio, input_rate), target))


def save_audio(path, audio, input_rate=None, *, codec="", container="", bit_rate=0,
               dtype=None, sample_rate=0, channels=0, overwrite=False,
               compression_level=None, codec_options=None) -> None:
    """将 Audio 或 NumPy 数组编码到文件 path。

    数组输入需指定原采样率 input_rate（Hz），形状为 (frames,) 或 (frames, channels)。
    codec 指定编码器，省略时使用输出容器的默认编码器。
    container 指定封装格式，默认从输出扩展名推断。bit_rate 单位为 bit/s，0 使用编码器默认值。
    sample_rate（Hz）和 channels 为 0 时沿用输入值。dtype 指定编码器接收的 PCM 类型。
    overwrite=True 允许覆盖已有文件。
    compression_level 指定压缩等级。libopus 范围为 0～10，默认 10，降低等级通常可加快编码。
    codec_options 是编码器私有选项的字符串字典。libopus 默认 {"vbr": "on"}。

    示例
        af.save_audio("output.flac", af.load_audio("input.wav"))
        af.save_audio("voice.wav", samples, 16000, codec="pcm_s16le")
    """
    with AudioEncoder(path, codec=codec, container=container, bit_rate=bit_rate,
                      compression_level=compression_level, codec_options=codec_options,
                      dtype=dtype, sample_rate=sample_rate, channels=channels,
                      overwrite=overwrite) as encoder:
        encoder.write(audio, input_rate)


def probe(source) -> dict:
    """读取文件路径或音频字节的媒体信息，返回含 container、duration 和 streams 的字典。

    duration 单位为秒。streams 中每个流的 index 可传给 stream_index。

    示例
        for stream in af.probe("video.mp4")["streams"]:
            print(stream["index"], stream["media_type"], stream["codec"])
    """
    if isinstance(source, (str, _os.PathLike)):
        return _native.probe(_path(source))
    return AudioDecoder(source).info()


def transcode_audio(source, output, *, codec="", container="", bit_rate=0,
                    dtype=None, sample_rate=0, channels=0, overwrite=False,
                    compression_level=None, codec_options=None) -> None:
    """将 source 文件的音频解码并重新编码到 output 文件。

    codec 指定编码器，省略时使用输出容器的默认编码器。
    container 指定封装格式，默认从输出扩展名推断。bit_rate 单位为 bit/s，0 使用编码器默认值。
    sample_rate（Hz）和 channels 为 0 时沿用输入值。dtype 指定编码器接收的 PCM 类型。
    overwrite=True 允许覆盖已有文件。
    compression_level 指定压缩等级。libopus 范围为 0～10，默认 10，降低等级通常可加快编码。
    codec_options 是编码器私有选项的字符串字典。libopus 默认 {"vbr": "on"}。

    示例
        af.transcode_audio("input.mp3", "voice.wav", sample_rate=16000, channels=1)
        af.transcode_audio("input.wav", "voice.m4a", codec="aac", bit_rate=128000)
    """
    _native.transcode_audio(
        _path(source),
        _path(output),
        _encode(codec=codec, container=container, bit_rate=bit_rate,
                compression_level=compression_level, codec_options=codec_options,
                dtype=dtype, sample_rate=sample_rate, channels=channels, overwrite=overwrite),
    )


def extract_audio(source, output, *, stream_index=None, codec="", container="",
                  bit_rate=0, dtype=None, sample_rate=0, channels=0, overwrite=False,
                  compression_level=None, codec_options=None) -> None:
    """从 source 文件提取一条音轨，写入 output 文件。

    stream_index 是音频来源文件中的绝对流索引，默认由 FFmpeg 选择音轨。
    codec 为空时复制音频包。要设置 bit_rate（bit/s）、sample_rate（Hz）、channels 或 dtype，
    需指定编码器，例如 codec="aac"。container 默认从输出扩展名推断。
    overwrite=True 允许覆盖已有文件。
    compression_level 指定压缩等级。libopus 范围为 0～10，默认 10，降低等级通常可加快编码。
    codec_options 是编码器私有选项的字符串字典。libopus 默认 {"vbr": "on"}。

    示例
        af.extract_audio("video.mp4", "audio.m4a", stream_index=1)
        af.extract_audio("video.mp4", "audio.wav", codec="pcm_s16le")
    """
    _native.extract_audio(
        _path(source),
        _path(output),
        _encode(stream_index=stream_index, codec=codec, container=container, bit_rate=bit_rate,
                compression_level=compression_level, codec_options=codec_options,
                dtype=dtype, sample_rate=sample_rate, channels=channels, overwrite=overwrite),
    )


def replace_audio(video, audio, output, *, stream_index=None, codec="", container="",
                  bit_rate=0, dtype=None, sample_rate=0, channels=0, overwrite=False,
                  compression_level=None, codec_options=None) -> None:
    """移除 video 的全部原音轨，写入 audio 中的一条音轨，保存到 output。

    三个位置参数均为文件路径。视频按包复制。新音轨从视频起点开始，
    视频时长已知时截断超出部分，音轨较短时不补静音。
    stream_index 是音频来源文件中的绝对流索引，默认由 FFmpeg 选择音轨。
    codec 为空时复制音频包。要设置 bit_rate（bit/s）、sample_rate（Hz）、channels 或 dtype，
    需指定编码器，例如 codec="aac"。container 默认从输出扩展名推断。
    overwrite=True 允许覆盖已有文件。
    compression_level 指定压缩等级。libopus 范围为 0～10，默认 10，降低等级通常可加快编码。
    codec_options 是编码器私有选项的字符串字典。libopus 默认 {"vbr": "on"}。

    示例
        af.replace_audio("video.mp4", "voice.m4a", "dub.mp4")
        af.replace_audio("video.mp4", "voice.wav", "dub.mp4", codec="aac", bit_rate=128000)
    """
    _native.replace_audio(
        _path(video),
        _path(audio),
        _path(output),
        _encode(stream_index=stream_index, codec=codec, container=container, bit_rate=bit_rate,
                compression_level=compression_level, codec_options=codec_options,
                dtype=dtype, sample_rate=sample_rate, channels=channels, overwrite=overwrite),
    )


def append_audio(video, audio, output, *, stream_index=None, codec="", container="",
                 bit_rate=0, dtype=None, sample_rate=0, channels=0, overwrite=False,
                 compression_level=None, codec_options=None) -> None:
    """保留 video 中的原音轨，追加 audio 中的一条音轨，保存到 output。

    三个位置参数均为文件路径。视频按包复制，新增音轨从视频起点开始。
    stream_index 是音频来源文件中的绝对流索引，默认由 FFmpeg 选择音轨。
    codec 为空时复制音频包。要设置 bit_rate（bit/s）、sample_rate（Hz）、channels 或 dtype，
    需指定编码器，例如 codec="aac"。container 默认从输出扩展名推断。
    overwrite=True 允许覆盖已有文件。
    compression_level 指定压缩等级。libopus 范围为 0～10，默认 10，降低等级通常可加快编码。
    codec_options 是编码器私有选项的字符串字典。libopus 默认 {"vbr": "on"}。

    示例
        af.append_audio("video.mp4", "english.m4a", "bilingual.mkv")
    """
    _native.append_audio(
        _path(video),
        _path(audio),
        _path(output),
        _encode(stream_index=stream_index, codec=codec, container=container, bit_rate=bit_rate,
                compression_level=compression_level, codec_options=codec_options,
                dtype=dtype, sample_rate=sample_rate, channels=channels, overwrite=overwrite),
    )


def capabilities(kind: str) -> dict:
    """按名称返回当前 FFmpeg 构建支持的组件及描述。

    kind 可选 "decoders"、"encoders"、"demuxers" 或 "muxers"。
    例如 "aac" in af.capabilities("encoders") 可检查 AAC 编码支持。
    """
    return _native.capabilities(("decoders", "encoders", "demuxers", "muxers").index(kind))


def devices(backend: str) -> dict:
    """列出 FFmpeg 输入后端的设备名称和描述，例如 af.devices("dshow")。"""
    return _native.devices(backend)


def stats() -> dict:
    """返回当前线程累计创建的缓冲区数、PCM 拼接复制字节数和转换调用次数。

    字段为 buffers_created、pcm_bytes_copied 和 conversion_calls。
    """
    return _native.stats()


_LOG_LEVELS = {
    "quiet": -8, "panic": 0, "fatal": 8, "error": 16, "warning": 24,
    "info": 32, "verbose": 40, "debug": 48, "trace": 56,
}


def set_log_level(level: _typing.Union[str, int] = "quiet") -> None:
    """设置进程内 FFmpeg 日志级别，默认静默。失败时仍会抛出异常。

    level 可用 quiet、panic、fatal、error、warning、info、verbose、debug、trace
    或 FFmpeg 整数级别。af.set_log_level("warning") 显示警告及更严重的日志，
    af.set_log_level() 恢复静默。
    """
    if isinstance(level, str):
        try:
            level = _LOG_LEVELS[level.lower()]
        except KeyError:
            raise ValueError(f"Unknown FFmpeg log level: {level!r}") from None
    _native.set_log_level(level)


set_log_level()


class AudioDecoder:
    """从文件路径、编码字节或 BytesIO 逐帧读取 Audio。

    dtype、sample_rate（Hz）、channels 设置输出格式，默认沿用源值。
    stream_index 选择文件中的绝对流索引。裸 PCM 需提供 input_format、
    input_sample_rate 和 input_channels。

    示例
        for frame in af.AudioDecoder("input.mp3", sample_rate=16000, channels=1):
            print(frame.frames)
    """

    def __init__(self, source, *, dtype=None, sample_rate=0, channels=0,
                 stream_index=None, input_format="", input_sample_rate=0, input_channels=0):
        self._decoder = _decoder(
            source,
            _decode(dtype=dtype, sample_rate=sample_rate, channels=channels,
                    stream_index=stream_index, input_format=input_format,
                    input_sample_rate=input_sample_rate, input_channels=input_channels),
        )

    @classmethod
    def stream(cls, *, dtype=None, sample_rate=0, channels=0,
               stream_index=None, input_format="", input_sample_rate=0, input_channels=0):
        """创建接收分块字节的解码器，需指定 input_format。

        示例
            decoder = af.AudioDecoder.stream(
                input_format="s16le", input_sample_rate=16000, input_channels=1
            )
            decoder.feed(chunk)
            decoder.finish_input()
            for frame in decoder:
                print(frame.frames)
        """
        obj = cls.__new__(cls)
        obj._decoder = _native.Decoder.stream(
            _decode(dtype=dtype, sample_rate=sample_rate, channels=channels,
                    stream_index=stream_index, input_format=input_format,
                    input_sample_rate=input_sample_rate, input_channels=input_channels)
        )
        return obj

    @classmethod
    def device(cls, backend: str, name: str, *, dtype=None,
               sample_rate=0, channels=0, stream_index=None,
               input_format="", input_sample_rate=0, input_channels=0):
        """打开 FFmpeg 输入设备，例如 af.AudioDecoder.device("dshow", "audio=设备名")。"""
        obj = cls.__new__(cls)
        obj._decoder = _native.Decoder.device(
            backend,
            name,
            _decode(dtype=dtype, sample_rate=sample_rate, channels=channels,
                    stream_index=stream_index, input_format=input_format,
                    input_sample_rate=input_sample_rate, input_channels=input_channels),
        )
        return obj

    def feed(self, data) -> None:
        """将一块连续的编码字节或裸 PCM 送入 stream() 创建的解码器。"""
        self._decoder.feed(_bytes(data))

    def finish_input(self) -> None:
        """标记输入结束。继续调用 read() 直到返回 None。"""
        self._decoder.finish_input()

    def info(self) -> dict:
        """返回当前容器、时长和各流信息，字段与 probe() 相同。"""
        return self._decoder.info()

    def seek(self, seconds: float) -> None:
        """定位到从文件起点算起的 seconds 秒，要求输入支持定位。"""
        self._decoder.seek(seconds)

    def read_all(self, stop: float = 0.0) -> Audio:
        """从当前位置读到绝对时间 stop（秒，不含终点），0 表示一直读到末尾。"""
        return Audio(*self._decoder.read_all(stop))

    def read(self) -> _typing.Optional[Audio]:
        """读取下一帧 Audio，结束时返回 None。需要继续 feed() 时抛出 BlockingIOError。"""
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
    """对连续的 PCM 分块进行重采样、声道转换和采样类型转换。

    dtype、sample_rate（Hz）、channels 指定输出格式，省略时沿用输入值。
    同一实例的各输入块需保持相同格式。

    示例
        converter = af.AudioConverter(sample_rate=16000, channels=1)
        for frame in af.AudioDecoder("input.wav"):
            block = converter.process(frame)
            print(block.frames)
        while (tail := converter.finish()) is not None:
            print(tail.frames)
    """

    def __init__(self, *, dtype=None, sample_rate=0, channels=0):
        self._converter = _native.Converter(_native.Format(dtype, sample_rate, channels))

    def process(self, audio, input_rate=None) -> Audio:
        """转换一块 Audio 或 NumPy 数组。数组需提供 input_rate（Hz）。返回的 Audio 可能为空帧。"""
        return Audio(*self._converter.process(*_pcm(audio, input_rate)))

    def finish(self) -> _typing.Optional[Audio]:
        """取出重采样器缓存的音频，重复调用直到返回 None。"""
        result = self._converter.finish()
        return None if result is None else Audio(*result)


class AudioEncoder:
    """逐块编码到文件或内存，正常退出 with 语句时自动调用 finish()。

    path 省略时写入内存，默认容器为 WAV。使用文件路径时按扩展名选择容器。
    codec、container、bit_rate（bit/s）、dtype、sample_rate（Hz）、channels
    和 overwrite 的含义与 save_audio() 相同。
    compression_level 指定压缩等级。libopus 范围为 0～10，默认 10，降低等级通常可加快编码。
    codec_options 是编码器私有选项的字符串字典。libopus 默认 {"vbr": "on"}。

    示例
        with af.AudioEncoder("output.wav") as encoder:
            for frame in af.AudioDecoder("input.mp3"):
                encoder.write(frame)
    """

    def __init__(self, path=None, *, codec="", container="", bit_rate=0,
                 dtype=None, sample_rate=0, channels=0, overwrite=False,
                 compression_level=None, codec_options=None):
        self._encoder = _native.Encoder(
            None if path is None else _path(path),
            _encode(codec=codec, container=container, bit_rate=bit_rate,
                    compression_level=compression_level, codec_options=codec_options,
                    dtype=dtype, sample_rate=sample_rate, channels=channels, overwrite=overwrite),
        )

    def write(self, audio, input_rate=None) -> None:
        """写入 Audio 或 NumPy 数组。数组需提供 input_rate（Hz）。每块输入格式应一致。"""
        self._encoder.write(*_pcm(audio, input_rate))

    def finish(self) -> None:
        """写出剩余音频包并完成文件封装，之后不能继续 write()。"""
        self._encoder.finish()

    def bytes(self) -> bytes:
        """返回内存编码结果。需省略 path 并先调用 finish()。"""
        return self._encoder.bytes()

    def __enter__(self):
        return self

    def __exit__(self, exc_type, *_):
        if exc_type is None:
            self.finish()


class AudioCapture:
    """采集系统播放声音或麦克风输入。退出 with 语句时自动停止。

    默认输出 16 kHz、单声道、float32。frame_ms 指定每块时长，默认 20 ms。
    buffer_ms 指定缓冲时长，默认 500 ms，溢出时丢弃最早的数据。
    device_id 指定设备时优先于 microphone。Windows 支持 WASAPI，
    macOS 13 及以上的系统采集需要屏幕与系统音频录制权限。

    示例
        with af.AudioCapture.microphone() as mic, af.AudioEncoder("voice.wav") as out:
            for _ in range(500):
                out.write(mic.read())
    """

    def __init__(self, *, microphone=False, device_id=None,
                 dtype=_np.float32, sample_rate=16000, channels=1,
                 frame_ms=20, buffer_ms=500):
        self._capture = _native.Capture(
            microphone, device_id, _native.Format(dtype, sample_rate, channels), frame_ms, buffer_ms
        )

    @classmethod
    def system(cls, *, device_id=None, dtype=_np.float32,
               sample_rate=16000, channels=1, frame_ms=20, buffer_ms=500):
        """采集系统播放声音。默认每次 read() 返回 320 个单声道采样点。"""
        return cls(device_id=device_id, dtype=dtype, sample_rate=sample_rate, channels=channels,
                   frame_ms=frame_ms, buffer_ms=buffer_ms)

    @classmethod
    def microphone(cls, *, device_id=None, dtype=_np.float32,
                   sample_rate=16000, channels=1, frame_ms=20, buffer_ms=500):
        """采集麦克风声音，省略 device_id 时使用默认麦克风。"""
        return cls(microphone=True, device_id=device_id,
                   dtype=dtype, sample_rate=sample_rate, channels=channels,
                   frame_ms=frame_ms, buffer_ms=buffer_ms)

    @classmethod
    def device(cls, device_id: str, *, dtype=_np.float32,
               sample_rate=16000, channels=1, frame_ms=20, buffer_ms=500):
        """用 AudioCapture.devices() 返回的 id 打开指定采集设备。"""
        return cls(device_id=device_id, dtype=dtype, sample_rate=sample_rate, channels=channels,
                   frame_ms=frame_ms, buffer_ms=buffer_ms)

    @staticmethod
    def devices() -> list:
        """返回设备字典列表。每项包含 id、name 和 source（system 或 microphone）。"""
        return _native.Capture.devices()

    def read(self) -> _typing.Optional[Audio]:
        """阻塞读取一块 Audio，等待时释放 GIL，停止后返回 None。"""
        result = self._capture.read()
        return None if result is None else Audio(*result)

    def info(self) -> dict:
        """返回最近一块的起始时间 timestamp_us（微秒）、累计丢帧数 dropped_frames 和源采样率 source_rate。"""
        return self._capture.info()

    def stop(self) -> None:
        """停止采集并唤醒阻塞的 read()，可以从另一线程调用。"""
        self._capture.stop()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.stop()

# Avioflow Python

## 安装

在项目根目录执行 `python -m pip install ./python`。用 `CMAKE_ARGS="-DFFMPEG_ROOT=/path/to/sdk"` 指定 FFmpeg SDK。GitHub Release 提供 Linux 和 Windows 的 x86_64、ARM64 Wheel。Linux Wheel 默认使用动态库，Windows Wheel 默认使用静态库。

## 交互式帮助

```python
import avioflow as af

help(af)
help(af.convert_audio)
help(af.transcode_audio)
help(af.replace_audio)
help(af.AudioCapture.system)
```

用 `print(af.replace_audio.__doc__)` 直接输出说明和示例。

## 日志

导入 avioflow 时将 FFmpeg 日志级别设为 `quiet`，处理失败仍会抛出异常。
用 `af.set_log_level("warning")` 显示警告和错误，`af.set_log_level()` 恢复静默。

## 读写音频

```python
import avioflow as av
import numpy as np

audio = av.load_audio("input.wav")
samples, rate = audio
clip = av.load_audio("input.wav", dtype=np.int16, sample_rate=16000,
                     channels=1, start=1.25, stop=2.5)
av.save_audio("clip.flac", clip)
av.save_audio("copy.wav", samples, rate)
pcm = av.convert_audio(audio, sample_rate=8000, dtype=np.float32)
av.transcode_audio("input.mp3", "output.wav")
```

`load_audio` 接受文件路径、bytes、bytearray、memoryview 和 BytesIO。起止时间以秒为单位，区间为 `[start, stop)`，`stop=0` 表示文件末尾。

`Audio.samples` 是形状为 `(frames, channels)` 的 NumPy 数组，直接引用解码或转换后的缓冲区。默认保留解码器采样类型。可指定 `uint8`、`int16`、`int32`、`int64`、`float32`、`float64`。输入可用一维单声道数组。非连续输入会复制为连续数组。

### Opus 编码

```python
av.transcode_audio(
    "speech.wav", "speech.ogg", codec="libopus",
    sample_rate=16000, channels=1, bit_rate=32000,
    compression_level=5, codec_options={"vbr": "constrained"},
)
```

`compression_level` 和 `codec_options` 省略时沿用编码器默认值。libopus 的复杂度范围为 0～10，默认 10。降低复杂度通常能缩短编码时间。

`codec_options` 的键和值均为字符串。libopus 的 `vbr` 可选 `on`（默认，可变码率）、`constrained`（约束可变码率）或 `off`（固定码率）。提取、替换或追加音轨时，需指定 `codec` 才能设置编码参数。

## 系统声音与麦克风

```python
with av.AudioCapture.system() as capture:
    while True:
        frame = capture.read()
        if frame is None:
            break
        asr.accept(frame.samples[:, 0], capture.info()["timestamp_us"])
```

`asr` 由应用提供。默认每次返回 20 ms 的 16 kHz 单声道 float32 音频。可设置 `sample_rate`、`channels`、`dtype`、`frame_ms` 和 `buffer_ms`。默认缓冲 500 ms，溢出时丢弃最早的数据。`info()` 返回块起始时间戳、累计丢帧数 `dropped_frames` 和源采样率 `source_rate`。

`read()` 阻塞时释放 GIL。另一线程调用 `stop()` 后，读取返回 `None`。用 `AudioCapture.microphone()` 打开麦克风，`AudioCapture.devices()` 枚举设备，`AudioCapture.device(id)` 打开指定设备。

Windows 使用 WASAPI。macOS 13 及以上的系统声音采集需要屏幕与系统音频录制权限。macOS 麦克风采集需要宿主应用 Info.plist 中的 `NSMicrophoneUsageDescription`。Linux 暂无原生采集后端。

## 流式音频

```python
with av.AudioEncoder(container="wav") as encoder:
    for frame in av.AudioDecoder("input.mp3", sample_rate=16000, channels=1):
        encoder.write(frame)
data = encoder.bytes()
```

- `AudioEncoder(path)` 写入文件。省略路径时写入内存，调用 `finish()` 或正常退出上下文后用 `bytes()` 取结果。
- `AudioDecoder.stream(input_format="s16le", input_sample_rate=16000, input_channels=1)` 接收分块输入。每次 `feed(data)` 后循环 `read()`，遇到 `BlockingIOError` 时送入下一块。调用 `finish_input()` 后读取至 `None`。
- `AudioConverter(sample_rate=16000).process(frame)` 转换音频。复用同一转换器处理连续输入，结束后循环调用 `finish()` 直到返回 `None`。

## 视频音轨

```python
info = av.probe("video.mp4")
av.extract_audio("video.mp4", "original.m4a")
av.replace_audio("video.mp4", "speech.wav", "dub.mp4", codec="aac", bit_rate=128000)
av.append_audio("video.mp4", "voice.m4a", "dual.mkv")
```

视频按包复制。音频默认复制，设置 `codec` 时转码。`stream_index` 指定音频来源文件中的绝对流索引。写入已有文件需要 `overwrite=True`。`av.capabilities("muxers")` 列出可用封装器。

## 多线程

每个线程使用独立的解码器、编码器和转换器。原生编解码和阻塞 I/O 期间释放 GIL。
同一实例被占用时再次调用会抛出 `RuntimeError`。采集仅允许一个读取者，其他线程可调用 `stop()`。
调用返回前不要修改输入缓冲区。返回的 NumPy 数组持有音频内存。

# Avioflow

Avioflow 是基于 FFmpeg 7.1 的 C/C++ 音视频处理库，支持音频编解码、重采样、格式转换和视频音轨操作。

- C++17 使用 [avioflow/avioflow.hpp](include/avioflow/avioflow.hpp)
- C 使用 [avioflow/c_api.h](include/avioflow/c_api.h)
- [Node.js 与 Electron](nodejs/README.md)
- [Python 与 NumPy](python/README.md)
- [WebAssembly、浏览器与 Node.js](wasm/README.md)
- [Go](go/README.md)、[Rust](rust/README.md)、[Java](java/README.md)

## 多线程

独立实例可并行执行。C 和 C++ 调用者负责串行访问同一实例，包括释放句柄。
采集允许一个读取线程和一个停止线程，释放前须等待读取结束。
错误和统计信息属于当前线程，下一次原生调用前读取错误。日志级别作用于进程。
输入缓冲区在调用期间保持有效且不可修改。借用模式的内存解码器要求输入持续有效至解码器销毁。

`python benchmarks/threads.py 256` 用固定任务数比较 1、2、4、8、16 线程的耗时、CPU 占用、吞吐量和 PCM 复制量。使用 `--per-thread` 固定每个线程的任务数，`--input` 指定音频文件。

## 读取、转换和保存音频

```cpp
#include <avioflow/avioflow.hpp>
using namespace avioflow;

auto native = load_audio("input.wav");
auto pcm = load_audio<int16_t>("input.wav", 16000, 1);
auto clip = load_audio("input.wav", {}, 1.25, 2.5);

auto stereo = convert_audio(pcm, AudioFormat::planar<float>(48000, 2));
const float* right = stereo.data<float>(1);

save_audio("output.flac", pcm);
transcode_audio("input.mp3", "output.wav");
```

| 调用 | 返回值 |
|---|---|
| `load_audio(path)` | 保留解码器原生采样类型、布局、采样率和声道数的音频 |
| `load_audio<T>(path, rate, channels)` | 交错存储的 T 类型音频，省略采样率或声道数时沿用源值 |
| `load_audio(path, AudioFormat::planar<T>())` | 每个声道单独存储的 T 类型音频 |
| `load_audio(path, options, start, stop)` | 以秒为单位的区间 `[start, stop)`，省略 `stop` 时读取到文件末尾 |

`T` 支持 `uint8_t`、`int16_t`、`int32_t`、`int64_t`、`float` 和 `double`。内存采用本机字节序。24 位 PCM 解码为 `int32_t`。

### 访问 PCM 数据

`AudioBuffer` 持有采样数据。`frames()` 返回每声道采样点数，`channels()` 返回声道数，`sample_rate()` 返回采样率（Hz）。

`data<T>()` 直接返回指针，T 必须匹配缓冲区的采样类型。交错布局用 `data<T>()[i * channels + ch]` 访问第 i 帧的第 ch 个声道，分平面布局用 `data<T>(ch)[i]`。缓冲区释放后指针失效。

`interleaved_view(ptr, total_samples, rate, channels)` 借用调用方的连续 PCM 内存。`total_samples` 是所有声道的元素总数。

### 编码参数

`compression_level` 指定压缩等级，`codec_options` 设置编码器私有选项。省略时使用 FFmpeg 编码器默认值。libopus 默认等级为 10，`vbr` 为 `on`。

```cpp
EncodeOptions opus;
opus.codec = "libopus";
opus.bit_rate = 32000;
opus.compression_level = 5;
opus.codec_options = {{"vbr", "constrained"}};
transcode_audio("speech.wav", "speech.ogg", opus);
```

C 接口使用 `AVF_ENCODE_OPTIONS_INIT` 初始化 `AvfEncodeOptions`。抽取或混流时使用 `AVF_TRACK_OPTIONS_INIT` 初始化 `AvfTrackOptions`，在 `audio` 字段设置编码参数。复制音轨时省略编码参数。

```c
AvfCodecOption items[] = {{"vbr", "constrained"}};
AvfEncodeOptions options = AVF_ENCODE_OPTIONS_INIT;
options.codec = "libopus";
options.bit_rate = 32000;
options.compression_level = 5;
options.codec_options = items;
options.codec_option_count = 1;
AvfStatus status = avf_transcode_audio("speech.wav", "speech.ogg", &options);
```

## 视频音轨

```cpp
auto info = probe("input.mp4");
const auto& first = info.stream(0);

extract_audio("input.mp4", "original.m4a");
replace_audio("input.mp4", "voice.m4a", "replaced.mp4");
append_audio("input.mp4", "voice.m4a", "bilingual.mkv");

TrackOptions options;
options.codec = "aac";
options.bit_rate = 192000;
replace_audio("input.mp4", "speech.wav", "dubbed.mp4", options);
```

- `probe()` 返回容器信息。`info.size()` 是流数量，`info.stream(i)` 返回第 i 条流的引用。
- `extract_audio()` 默认提取 FFmpeg 选出的最佳音轨。`options.stream_index` 指定音频来源文件中的绝对流索引。
- `replace_audio()` 移除全部原音轨后写入新音轨。`append_audio()` 保留原音轨并追加一条音轨。
- 视频按包复制。音频默认按包复制，设置 `options.codec` 后转码。
- 外部音轨对齐主视频起点。视频时长已知时，超出部分会被截断，按包复制的精度为一个音频包。音频较短时不补静音。

文件输出默认保留已有文件。设置 `options.overwrite = true` 可覆盖。

## 流式处理

```cpp
AudioDecoder decoder("input.mp3", AudioFormat::interleaved<int16_t>(16000, 1));
AudioEncoder encoder("output.wav");

while (auto frame = decoder.read()) {
    encoder.write(frame);
}
encoder.finish();
```

`read()` 每次返回一帧音频，结束时返回空缓冲对象。输出格式与解码格式一致时，缓冲对象直接持有解码帧。`encoder.finish()` 写出剩余音频包和容器尾部。同一实例上的调用串行执行。

独立转换使用 `AudioConverter::process()` 逐块送入 PCM。输入结束后循环调用 `finish()`，直到返回空缓冲对象。

### 分块输入

1. 用 `AudioDecoder::stream(options)` 创建解码器。`input_format` 指定输入格式，裸 PCM 还需设置 `input_sample_rate` 和 `input_channels`。
2. 调用 `feed(data, size)` 后循环调用 `try_read()`。`Frame` 表示可读取 `result.buffer`，`NeedInput` 表示需要下一块数据。
3. 输入结束后调用 `finish_input()`，继续读取至 `End`。

容器输入累计 32 KiB 或收到结束标记后开始探测。裸 PCM 按完整采样帧读取。

### 内存和设备

| 调用 | 行为 |
|---|---|
| `AudioDecoder::memory(data, size)` | 复制输入字节 |
| `AudioDecoder::memory(data, size, options, true)` | 借用输入字节，调用方保持数据有效且不变，直到解码器销毁 |
| `AudioEncoder::memory()` | 默认编码为 WAV，调用 `finish()` 后用 `bytes()` 取得文件内容 |
| `devices("dshow")` | 枚举 DirectShow 输入设备 |
| `AudioDecoder::device("dshow", "audio=设备名")` | 打开指定设备 |

## 系统声音与麦克风

Windows 通过 WASAPI Loopback 采集播放设备的混音。macOS 13 及以上通过 ScreenCaptureKit 采集系统声音，需要在系统设置中允许屏幕与系统音频录制。采集期间声音继续从原设备播放。Linux 上 `avf_capture_open()` 返回 `AVF_ERROR_UNSUPPORTED`。

在工作线程中打开采集并读取音频。下例中的 `asr` 由应用提供。

```cpp
auto capture = AudioCapture::system();
while (auto frame = capture.read()) {
    auto info = capture.info();
    asr.accept(frame.data<float>(), frame.frames(), info.timestamp_us);
}
```

默认输出 16 kHz 单声道 `float`，每块 20 ms（320 个采样点）。`timestamp_us` 是最近一块首个采样点在采集时间线上的位置，单位为微秒。异步识别时可将 `frame` 移入识别队列，保持数据有效。

- `AudioCapture::microphone()` 采集默认麦克风。macOS 应用在 Info.plist 中填写 `NSMicrophoneUsageDescription`。
- `AudioCapture::devices()` 返回设备列表，`AudioCapture::device(id)` 打开指定设备。macOS 提供一个系统混音源和各个麦克风。
- `AudioCapture::system(AudioFormat::interleaved<int16_t>(16000, 1))` 输出单声道 S16。用 `CaptureOptions` 的 `output`、`frame_ms` 和 `buffer_ms` 设置格式、分块时长和缓冲时长。
- 缓冲区默认保留 500 ms 音频。溢出时丢弃最早的数据，`info.dropped_frames` 按源采样率 `info.source_rate` 统计累计丢帧数。
- 一个线程调用阻塞式 `read()`，另一线程可用 `stop()` 唤醒它。停止后读取返回空缓冲对象。等读取线程退出后再销毁采集对象。设备断开或 Windows 默认端点变更导致读取报错时，重新打开采集。

[录音示例](examples/capture-audio.cpp) 的用法如下。

```sh
capture-audio list
capture-audio system desktop.wav 10
capture-audio microphone speech.wav 10
```

## C 接口

`avf_capture_open(NULL, &capture)` 使用默认系统声音配置。自定义选项用 `AVF_CAPTURE_OPTIONS_INIT` 初始化。`avf_capture_read()` 成功时用 `avf_audio_free()` 释放每块音频。`avf_capture_stop()` 使阻塞读取返回 `AVF_EOF`，读取结束后用 `avf_capture_free()` 释放采集对象。

使用 `AVF_DECODE_OPTIONS_INIT`、`AVF_ENCODE_OPTIONS_INIT` 和 `AVF_TRACK_OPTIONS_INIT` 初始化选项。`AVF_LAYOUT_AUTO` 沿用源布局，`AVF_LAYOUT_PLANAR` 的值为 0。

`avf_decoder_read()` 成功时返回 `AVF_OK`，输出的缓冲区由调用方用 `avf_audio_free()` 释放。`AVF_NEED_INPUT` 表示需要更多数据，`AVF_EOF` 表示读取结束。负值表示失败，`avf_last_error()` 返回当前线程的错误信息。

[C 读写示例](tests/c_api.c) · [C++ 流式转码示例](examples/stream-audio.cpp)

## 构建和集成

```sh
cmake -S . -B build -DBUILD_SHARED_LIBS=ON \
  -DAVIOFLOW_BUILD_TOOLS=ON -DAVIOFLOW_BUILD_EXAMPLES=ON \
  -DAVIOFLOW_BUILD_BENCHMARKS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$PWD/build/sdk"
```

`-DFFMPEG_ROOT=/path/to/sdk` 指定包含 `lib/cmake/FFmpeg/FFmpegConfig.cmake` 的 SDK。Linux 的 Python、Node.js 和 JNI 模块静态链接时要求 FFmpeg 及其依赖均使用 `-fPIC` 编译，默认下载固定版本并校验 SHA256。其他 Linux 本机构建优先从 `../ffmpeg-build/outputs` 查找匹配的 SDK。视频输出所需的封装器见 [FFmpeg 配置](docs/formats.md)。

下游项目可使用 `pkg-config --cflags --libs avioflow` 或 CMake。

```cmake
find_package(avioflow CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE avioflow::avioflow)
```

动态库只导出 C 符号。C++ 封装由调用方编译，同一份库支持 libstdc++ 的 ABI 0 和 ABI 1。

## 工具和基准

[命令行工具](tools/avioflow-cli.cpp) 支持 `probe`、`extract`、`replace` 和 `append`。

[性能基准](benchmarks/audio-benchmark.cpp) 使用 `audio-benchmark INPUT [EXTRACT_OUTPUT]` 测量首帧延迟、实时倍速、吞吐量和进程峰值内存。`avf_audio_stats()` 统计当前线程创建的音频缓冲对象数、拼接 PCM 时复制的字节数和 SWR 调用次数。

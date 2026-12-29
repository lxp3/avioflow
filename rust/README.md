# Avioflow Rust

```toml
[dependencies]
avioflow = "0.10"
```

编译依赖 C++17 和 CMake 3.20 以上版本。使用 `AVIOFLOW_CMAKE_ARGS=-DFFMPEG_ROOT=/path/to/sdk` 指定静态 FFmpeg SDK。

```rust
use avioflow::*;

fn convert() -> Result<()> {
    let output = Format {
        dtype: SampleFormat::S16, sample_rate: 16000, channels: 1,
        ..Default::default()
    };
    let audio = load_audio("input.flac", &DecodeOptions { output, ..Default::default() })?;
    save_audio("output.wav", &audio, &EncodeOptions::default())
}
```

- `Audio.data` 为本机字节序的交错 PCM，支持 U8、S16、S32、S64、F32、F64。
- `probe` 读取元数据。`AudioDecoder::open`、`memory`、`stream` 分别打开文件、内存或分块输入。`seek` 和 `read_all` 使用绝对秒数，`read_all(0.)` 读取至末尾。
- `read()` 返回 `Read::Frame`、`NeedInput` 或 `Eof`。分块输入调用 `feed` 和 `finish_input`。
- `AudioEncoder::open` 或 `memory` 创建编码器。通过 `EncodeOptions` 设置 `compression_level` 与 `codec_options`，调用 `write`、`finish`，内存输出用 `bytes()` 借用。
- `convert_audio` 转换整段音频。连续分块使用 `AudioConverter::new`、`process`，结束时调用 `finish` 直到返回 `None`。

实例实现 `Send`，通过 `&mut self` 独占操作。各线程独立持有实例。输出 PCM 由 `Audio` 持有，原生句柄由 `Drop` 释放。

# Avioflow Go

使用 Go 1.18 及以上版本、cgo 和 pkg-config。先安装同一源码版本的 C 库，将安装目录下的 `lib/pkgconfig` 加入 `PKG_CONFIG_PATH`。

```go
import av "github.com/lxp3/avioflow/go"

func convert() error {
    opts := av.DecodeOptions{Output: av.Format{Dtype: av.S16, SampleRate: 16000, Channels: 1}}
    audio, err := av.LoadAudio("input.flac", opts)
    if err != nil { return err }
    return av.SaveAudio("output.wav", audio, av.EncodeOptions{})
}
```

- `Audio.Data` 为本机字节序的交错 PCM，`Frames()` 返回每声道采样点数。支持 U8、S16、S32、S64、F32、F64。
- `Probe(path)` 读取容器和流信息。`OpenDecoder`、`MemoryDecoder`、`StreamDecoder` 分别打开文件、内存和分块输入。
- `SeekSeconds(t)` 定位，`ReadAll(stop)` 读到绝对秒数 stop，0 表示末尾。
- 分块输入调用 `Feed` 和 `FinishInput`。`ReadFrame()` 返回 `ErrNeedInput` 时继续送入数据，返回 `io.EOF` 时结束。
- `OpenEncoder` 或 `MemoryEncoder` 创建编码器。调用 `Write`、`Finish`，内存输出用 `Bytes()` 读取。`EncodeOptions` 可设置 `CompressionLevel` 和 `CodecOptions`。
- `ConvertAudio` 转换整段音频。连续分块使用 `NewConverter`、`Process`，结束时调用 `Finish` 直到 `io.EOF`。

每个 goroutine 使用独立实例，创建成功后用 `defer d.Close()` 释放。同一实例并发调用返回 `ErrBusy`。输入在调用期间不可修改，输出由 Go 持有。

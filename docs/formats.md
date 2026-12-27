# FFmpeg 配置

## 查询支持的格式

`avioflow::capabilities()` 返回所链接的 FFmpeg SDK 中各组件的名称和说明。

| 参数 | 查询内容 |
|---|---|
| `AVF_DECODERS` | 音频解码器 |
| `AVF_ENCODERS` | 音频编码器 |
| `AVF_DEMUXERS` | 输入容器和格式 |
| `AVF_MUXERS` | 输出容器和格式 |

## 音轨操作所需组件

| 操作 | FFmpeg 组件 |
|---|---|
| 从 MP4 解码音频 | `mov` 解封装器和对应的音频解码器 |
| 从 MP4 提取 AAC 并保存为 M4A | `mov` 解封装器和 `ipod` 封装器 |
| 将 ADTS AAC 写入 MP4 | `aac` 解封装器、`aac_adtstoasc` 码流过滤器和 `mp4` 封装器 |
| 追加音轨并保存为 MKV | 输入文件对应的解封装器和 `matroska` 封装器 |
| 从视频导出 16 位 PCM WAV | 输入文件对应的解封装器、音频解码器、`pcm_s16le` 编码器和 `wav` 封装器 |

音频支持标准声道掩码和未指定声道位置的布局，最多 64 声道。

## Linux 构建

`ffmpeg-build/ffmpeg_configure_flags.txt` 指定 FFmpeg 7.1 的编译选项。构建依赖 NASM、pkg-config 和 LAME、Opus、Vorbis、Speex、OpenSSL 开发文件。动态库打包使用 patchelf。

静态 SDK 从 `$DEPS_PREFIX/lib` 收集第三方静态库，默认目录为 `/opt/ffmpeg-deps/lib`。链接到动态库的静态库使用 `-fPIC` 编译。

```sh
cd ../ffmpeg-build
ENABLE_SHARED=0 ./build-linux.sh
ENABLE_SHARED=1 ./build-linux.sh
cd ../avioflow
BUILD_DIR=build-native-shared ./build.sh -DBUILD_SHARED_LIBS=ON
BUILD_DIR=build-native-static ./build.sh -DBUILD_SHARED_LIBS=OFF
```

容器集成测试使用系统的 `ffmpeg` 生成含 B 帧的视频，用 `ffprobe` 比较音轨处理前后各视频包的 SHA256。

## CPU 加速

Linux x86_64 构建启用 NASM、内联汇编和运行时 CPU 检测。编译参数 `-msse4.2 -mavx2` 要求处理器支持 SSE4.2 和 AVX2。

FFmpeg 的 WebAssembly 构建使用 Emscripten 的 `-msimd128` 生成 128 位 SIMD 指令。

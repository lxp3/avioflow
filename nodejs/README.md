# Avioflow for Node.js

Node-API 8，支持 CommonJS 和 ESM。桌面应用在 Electron 主进程或 Node Worker 中加载。使用 ASAR 时将 `**/*.node` 放入 unpacked 目录。

```js
import av from "avioflow";
// CommonJS 使用 const av = require("avioflow")

const info = av.probe("speech.wav");
const audio = av.loadAudio("speech.wav", {
  dtype: "s16", sampleRate: 16000, channels: 1, start: 0.5, stop: 2
});
av.saveAudio("clip.flac", audio);
av.transcodeAudio("speech.wav", "speech.ogg", {
  codec: "libopus", bitRate: 32000, compressionLevel: 5,
  codecOptions: { vbr: "constrained" }
});
```

`Audio.samples` 是交错排列的 TypedArray。`frames` 为每个声道的采样点数。支持 auto、u8、s16、s32、s64、f32、f64。auto 保留解码采样类型。时间单位为秒，区间包含起点，不含终点。libopus 默认复杂度 10、vbr 为 on。

## 分块读取

```js
const decoder = new av.AudioDecoder("input.flac", { dtype: "f32" });
try {
  decoder.seek(60);
  const clip = decoder.readAll(62);
  const next = decoder.read();
} finally {
  decoder.close();
}
```

`readAll(stop)` 使用绝对截止时间。文件结束时 `read()` 返回 null。推流用 `AudioDecoder.stream({inputFormat:"s16le",inputSampleRate:16000,inputChannels:1})`，通过 `feed(bytes)` 追加数据，`read()` 返回 undefined 时继续喂入。输入结束调用 `finishInput()` 并读取至 null。

`AudioEncoder` 接受文件路径或 null。逐块调用 `write(audio)`，调用 `finish()` 后内存编码器可通过 `bytes()` 取结果。`AudioConverter.process()` 逐块转换，循环调用 `finish()` 直到返回 null。使用完毕调用 `close()`。

`extractAudio`、`replaceAudio` 和 `appendAudio` 默认复制音轨，指定 codec 时转码。通过 `capabilities("encoders")` 查询编码器。所有操作同步执行，长任务放入 Worker。完整参数见 [类型声明](src/index.d.ts)。

## 构建

在 avioflow 根目录执行，构建环境使用 Node.js 22 和 CMake 3.20 或更高版本。

```sh
npm ci --prefix nodejs --ignore-scripts
npm --prefix nodejs run build -- --CDFFMPEG_ROOT=/path/to/static-sdk
AVIOFLOW_BINDINGS_PATH="$PWD/build-nodejs/bin/avioflow.node" npm --prefix nodejs test
```

Linux 的 FFmpeg 和所有第三方静态库都要使用 `-fPIC`。用 `FFMPEG_ROOT=/path/to/static-sdk bash nodejs/scripts/build-linux.sh` 在 manylinux_2_28 中构建并检查 glibc 符号版本。省略 FFMPEG_ROOT 时使用 CMake 配置的 SDK。

平台包路径为 `nodejs/npm-packages/@lxp3/<platform>-<arch>/avioflow.node`，对应 Node 的 process.platform 和 process.arch。主包按当前进程架构加载平台包。本地联调可设置 AVIOFLOW_BINDINGS_PATH 指向原生模块绝对路径。

## Node-API 运行包

在主库根目录运行 `node nodejs/scripts/package-runtime.mjs`。脚本读取 `version.txt`，将 JavaScript 接口、类型声明和当前平台的原生模块打包到 `build-nodejs/release`，同时生成同名的 `.sha256` 校验文件。

推送与 `version.txt` 一致的 `v<版本>-node` 标签后，Node-API 工作流在 Linux、macOS 和 Windows 的 x64、arm64 上构建。测试通过后将六个运行包和校验文件发布到 GitHub Releases。手动运行工作流只生成 Actions 构建产物。

运行包命名为 `avioflow-node-v<版本>-<platform>-<arch>.tar.gz`。在应用目录中将其解压到 `node_modules`，即可通过 `require("avioflow")` 或 `import av from "avioflow"` 加载。

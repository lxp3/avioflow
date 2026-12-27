# Avioflow WebAssembly

浏览器与 Node.js 18+ 使用同一个 ES 模块。音频处理需要 WebAssembly SIMD 和 BigInt。

## 读取与保存

```js
import {createAvioflow} from "avioflow-wasm";

const av = await createAvioflow();
const data = await (await fetch("/input.wav")).arrayBuffer();
const audio = av.loadAudio(data, {dtype: "s16", sampleRate: 16000, channels: 1});
const pcm = av.convertAudio(audio, {dtype: "f32"});
const wav = av.saveAudio(null, pcm);
```

`loadAudio` 接收 ArrayBuffer、TypedArray、Node.js Buffer 或虚拟文件路径。可用 `start` 和 `stop` 指定以秒为单位的区间。返回值包含 `samples`、`frames`、`channels` 和 `sampleRate`。

`samples` 按声道交错排列，使用 `samples[frame * channels + channel]` 访问。默认保留解码后的采样类型。可指定 `u8`、`s16`、`s32`、`s64`、`f32`、`f64`。返回的数组独立持有数据，关闭解码器后仍可使用。

## 浏览器采集

在 HTTPS 页面或 localhost 上，由点击事件调用 `AudioCapture.system()`。选择支持音频的标签页、窗口或屏幕并勾选共享音频。可选来源取决于浏览器和操作系统。

```js
import {AudioCapture} from "avioflow-wasm";

let capture;
startButton.onclick = async () => {
    capture = await AudioCapture.system();
    try {
        let frame;
        while ((frame = await capture.read())) {
            asr.accept(frame.samples, capture.info().timestampUs);
        }
    } finally {
        await capture.stop();
    }
};
stopButton.onclick = () => capture?.stop();
```

`asr` 由应用提供。浏览器通过 AudioWorklet 输出单声道 Float32Array。默认采样率 16000 Hz，每块 20 ms，缓冲 500 ms。用 `sampleRate`、`frameMs`、`bufferMs` 调整。缓冲区满时丢弃最早的数据。`info()` 返回最近读取的时间戳、累计丢帧数 `droppedFrames` 和工作采样率 `sourceRate`。

`AudioCapture.devices()` 列出麦克风，`AudioCapture.microphone({deviceId})` 打开指定麦克风。省略参数使用默认麦克风。Node.js 端通过应用传入音频数据。

## 视频音轨

```js
import {readFileSync, writeFileSync} from "node:fs";

av.FS.writeFile("/video.mp4", readFileSync("video.mp4"));
av.FS.writeFile("/voice.wav", readFileSync("voice.wav"));
const info = av.probe("/video.mp4");
av.extractAudio("/video.mp4", "/original.m4a");
av.replaceAudio("/video.mp4", "/voice.wav", "/dub.mp4", {codec: "aac"});
av.appendAudio("/video.mp4", "/original.m4a", "/dual.mkv");
writeFileSync("dual.mkv", av.FS.readFile("/dual.mkv"));
```

视频按包复制，音频默认复制，设置 `codec` 时转码。`streamIndex` 指定音频来源文件中的绝对流索引。覆盖已有输出时设置 `overwrite: true`。用 `av.FS.unlink(path)` 释放虚拟文件占用的内存。大文件可挂载 `av.FS.filesystems.NODEFS` 或在浏览器 Worker 中挂载 `WORKERFS`。

## 流式处理

```js
const decoder = new av.AudioDecoder(data, {sampleRate: 16000});
const encoder = new av.AudioEncoder();
try {
    let frame;
    while ((frame = decoder.read())) encoder.write(frame);
    encoder.finish();
    const bytes = encoder.bytes();
} finally {
    decoder.close();
    encoder.close();
}
```

`av.AudioDecoder.stream({inputFormat: "s16le", inputSampleRate: 16000, inputChannels: 1})` 接收分块 PCM。调用 `feed(data)` 后循环 `read()`，`undefined` 表示需要更多输入。输入结束后调用 `finishInput()` 并读取至 `null`。

`new av.AudioConverter({sampleRate: 16000})` 创建转换器。用 `process(frame)` 转换连续音频，末尾循环 `finish()` 直到返回 `null`，最后调用 `close()`。

## 构建

仓库中的 `dist` 包含编译好的引擎。源码构建使用 Emscripten 5.0.0 和 FFmpeg 7.1 WASM 静态库。默认 SDK 路径为项目根目录的 `../ffmpeg-build/outputs/ffmpeg-7.1-wasm`。FFmpeg 构建选项见 [WASM 工作流](../.github/workflows/wasm.yml)。

在项目根目录激活 emsdk 后执行以下命令。

```sh
npm --prefix wasm run build
npm --prefix wasm test
(cd wasm && npm pack)
```

指定 SDK 时使用 `emcmake cmake -S . -B build-wasm -DFFMPEG_ROOT=/path/to/sdk -DCMAKE_BUILD_TYPE=Release`，然后执行 `cmake --build build-wasm --parallel`。

运行 `python3 -m http.server 8000`，打开 [浏览器采集测试](http://localhost:8000/wasm/tests/test-browser.html)。

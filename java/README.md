# Avioflow Java

同时添加 API 和平台原生库依赖。下例使用 Linux x86_64。

```kotlin
dependencies {
    implementation("io.github.lxp3:avioflow:0.10.0")
    runtimeOnly("io.github.lxp3:avioflow:0.10.0:linux-x86_64")
}
```

Maven

```xml
<dependency>
  <groupId>io.github.lxp3</groupId>
  <artifactId>avioflow</artifactId>
  <version>0.10.0</version>
</dependency>
<dependency>
  <groupId>io.github.lxp3</groupId>
  <artifactId>avioflow</artifactId>
  <version>0.10.0</version>
  <classifier>linux-x86_64</classifier>
  <scope>runtime</scope>
</dependency>
```

可用平台包括 `linux-x86_64`, `linux-aarch64`, `macos-x86_64`,
`macos-aarch64`, `windows-x86_64`, `windows-aarch64`.

```java
import io.github.lxp3.avioflow.*;

DecodeOptions options = new DecodeOptions();
options.output = new AudioFormat(AudioFormat.Dtype.S16, 16000, 1);
Audio audio = Avioflow.loadAudio("input.flac", options);
Avioflow.saveAudio("output.wav", audio, new EncodeOptions());
```

- `Audio.data` 为本机字节序的交错 PCM，支持 U8、S16、S32、S64、F32、F64。
- `Avioflow.probe` 读取元数据。用 `new AudioDecoder(path, options)`、`AudioDecoder.memory` 或 `AudioDecoder.stream` 打开文件、内存或分块输入。`seek`、`readAll(stop)` 使用绝对秒数，`readAll()` 读取至末尾。
- 分块输入调用 `feed` 和 `finishInput`。`read()` 返回 null 表示结束，抛出 `AudioDecoder.NeedInputException` 时需继续输入。
- `AudioEncoder` 支持文件输出和 `memory` 内存输出。使用 `EncodeOptions.compressionLevel` 和 `codecOptions` 设置编码参数，调用 `write`、`finish`，内存输出用 `bytes()` 读取。
- `Avioflow.convertAudio` 转换整段音频。连续分块使用 `AudioConverter.process`，结束时调用 `finish` 直到返回 null。

独立实例可并行执行。同一实例重入抛出 `IllegalStateException`。使用 try-with-resources 释放原生句柄。输入在调用期间不可修改，输出由 Java 持有。

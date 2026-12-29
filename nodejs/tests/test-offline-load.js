import assert from "node:assert/strict";
import { readFileSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";
import { Worker, isMainThread } from "node:worker_threads";
import av, { AudioDecoder } from "../src/index.js";

assert.equal(
  createRequire(import.meta.url)("avioflow").AudioDecoder,
  AudioDecoder,
);
const src = fileURLToPath(
  new URL("../../public/wavs/zh-s16.wav", import.meta.url),
);
const data = readFileSync(src);
const wav = av.loadAudio(data);
assert(wav.samples instanceof Int16Array);
assert.equal(wav.frames, 89472);
assert.equal(av.probe(src).streams[0].sampleRate, 16000);
// Each Worker must retain its own JS objects, error state and PCM buffers.
const own = new AudioDecoder(data);
assert.throws(() => own.seek(-1));
const chunk = own.readAll(0.1);
own.close();
assert.deepEqual(chunk.samples, wav.samples.subarray(0, 1600));
const d = new AudioDecoder(src, { dtype: "f32" });
d.seek(1);
assert.equal(d.readAll(1.5).frames, 8000);
d.close();
d.close();
assert.throws(() => d.read(), /closed/);
assert.throws(() => av.loadAudio(src, { channels: -1 }));
assert.throws(() => new AudioDecoder("missing.wav"));
assert.deepEqual(
  av.loadAudio(av.saveAudio(null, wav, { container: "flac" })).samples,
  wav.samples,
);
const dir = mkdtempSync(join(tmpdir(), "avioflow-"));
try {
  const file = join(dir, "语音.ogg");
  if ("libopus" in av.capabilities("encoders")) {
    av.transcodeAudio(src, file, {
      codec: "libopus",
      bitRate: 32000,
      compressionLevel: 5,
      codecOptions: { vbr: "constrained" },
    });
    assert.equal(av.probe(file).streams[0].codec, "opus");
    assert.throws(
      () =>
        new av.AudioEncoder(null, {
          container: "ogg",
          codec: "libopus",
          compressionLevel: 11,
        }),
    );
  }
} finally {
  rmSync(dir, { recursive: true });
}
if (isMainThread) {
  await Promise.all(
    [1, 2].map(
      () =>
        new Promise((resolve, reject) => {
          const w = new Worker(new URL(import.meta.url));
          w.on("error", reject);
          w.on("exit", (code) =>
            code ? reject(new Error("worker exited " + code)) : resolve(),
          );
        }),
    ),
  );
  console.log(
    process.version,
    "NAPI",
    process.versions.napi,
    "CJS, ESM, codec and workers passed",
  );
}

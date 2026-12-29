import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createAvioflow, AudioCapture } from "avioflow-wasm";

const av = await createAvioflow();
const wav = readFileSync(
  new URL("../../public/wavs/zh-s16.wav", import.meta.url),
);
const src = av.loadAudio(wav);

test("native PCM ownership, formats, range and error recovery", () => {
  assert.equal(src.sampleRate, 16000);
  assert(src.samples instanceof Int16Array);
  for (const [dtype, expected] of Object.entries({
    u8: Uint8Array,
    s16: Int16Array,
    s32: Int32Array,
    s64: BigInt64Array,
    f32: Float32Array,
    f64: Float64Array,
  })) {
    const frame = av.loadAudio(wav, {
      dtype,
      sampleRate: 8000,
      channels: 2,
      start: 0.1,
      stop: 0.3,
    });
    assert(frame.samples instanceof expected);
    assert.equal(frame.frames, 1600);
    assert.equal(frame.samples.length, 3200);
  }
  assert.throws(() => av.loadAudio(new Uint8Array([0, 1, 2])), Error);
  assert.throws(() => av.loadAudio(wav, { dtype: "bad" }), TypeError);
  assert.throws(() => av.probe("/missing"), /open input/);
  assert("wav" in av.capabilities("muxers"));
  assert.deepEqual(av.loadAudio(av.saveAudio(null, src)).samples, src.samples);
  assert(av.stats().buffersCreated > 0);
});

test("streaming PCM, converter tail and encoder", () => {
  const d = av.AudioDecoder.stream({
    inputFormat: "s16le",
    inputSampleRate: 16000,
    inputChannels: 1,
  });
  const c = new av.AudioConverter({ sampleRate: 8000 });
  const e = new av.AudioEncoder();
  try {
    assert.equal(d.read(), undefined);
    const data = new Uint8Array(src.samples.buffer);
    d.feed(data.subarray(0, 3));
    d.feed(data.subarray(3));
    d.finishInput();
    for (let f; (f = d.read()) !== null;) e.write(c.process(f));
    for (let f; (f = c.finish());) e.write(f);
    e.finish();
    const out = av.loadAudio(e.bytes());
    assert.equal(out.frames, src.frames / 2);
    assert.deepEqual(
      out.samples,
      av.convertAudio(src, { sampleRate: 8000 }).samples,
    );
  } finally {
    d.close();
    c.close();
    e.close();
  }
});
test("virtual files", () => {
  av.FS.writeFile("/in.wav", wav);
  av.transcodeAudio("/in.wav", "/out.flac");
  assert.equal(av.probe("/out.flac").streams[0].codec, "flac");
  const d = new av.AudioDecoder("/out.flac");
  try {
    assert.equal(d.info().streams[0].channels, 1);
    assert.deepEqual(d.readAll().samples, src.samples);
  } finally {
    d.close();
  }
});
test("Node has no browser capture", async () => {
  await assert.rejects(AudioCapture.system(), /browser/);
});

test("encoder compression level and private options", () => {
  const opts = {
    container: "flac",
    compressionLevel: 0,
    codecOptions: { lpc_type: "fixed" },
  };
  const data = av.saveAudio(null, src, opts);
  assert.deepEqual(av.loadAudio(data).samples, src.samples);
  assert.throws(() => av.saveAudio(null, src, { ...opts, compressionLevel: -1 }), RangeError);
  assert.throws(() => av.saveAudio(null, src, { ...opts, codecOptions: { bad: "1" } }), /bad/);
});

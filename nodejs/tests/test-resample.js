import assert from "node:assert/strict";
import * as av from "avioflow";
const input = {
  samples: new Int16Array(16100).subarray(100),
  sampleRate: 16000,
  channels: 1,
};
for (const [dtype, Type] of Object.entries({
  u8: Uint8Array,
  s16: Int16Array,
  s32: Int32Array,
  s64: BigInt64Array,
  f32: Float32Array,
  f64: Float64Array,
})) {
  const opts = { dtype, channels: 2, sampleRate: 8000 };
  const converted = av.convertAudio(input, opts);
  assert(converted.samples instanceof Type);
  assert.equal(converted.frames, 8000);
  const c = new av.AudioConverter(opts);
  let frames = c.process(input).frames,
    tail;
  while ((tail = c.finish())) frames += tail.frames;
  c.close();
  assert.equal(frames, 8000);
}

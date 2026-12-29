import assert from "node:assert/strict";
import { AudioDecoder } from "avioflow";
const d = AudioDecoder.stream({
  inputFormat: "s16le",
  inputSampleRate: 16000,
  inputChannels: 1,
});
const chunk = new Uint8Array(3200);
let frames = 0;
for (let i = 0; i < 20; i++) {
  d.feed(chunk);
  let a;
  while ((a = d.read())) frames += a.frames;
  assert.equal(a, undefined);
}
d.finishInput();
let a;
while ((a = d.read())) frames += a.frames;
assert.equal(a, null);
assert.equal(frames, 32000);
d.close();

import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";

test("bounded capture queue preserves recent audio and timestamps", () => {
  let Processor;
  const messages = [];
  const port = { postMessage: (data) => messages.push(data) };
  vm.runInNewContext(
    readFileSync(new URL("../src/worklet.js", import.meta.url), "utf8"),
    {
      sampleRate: 16000,
      AudioWorkletProcessor: class {
        port = port;
      },
      registerProcessor: (_, cls) => {
        Processor = cls;
      },
    },
  );
  const p = new Processor({ processorOptions: { frameMs: 20, bufferMs: 40 } });
  const input = Float32Array.from({ length: 960 }, (_, i) => i);
  p.process([[input]]);
  port.onmessage();
  assert.equal(messages[0].timestampUs, 20000);
  assert.equal(messages[0].droppedFrames, 320);
  assert.equal(messages[0].samples[0], 320);
  port.onmessage();
  port.onmessage();
  assert.equal(messages.length, 2);
  p.process([[input.subarray(0, 320)]]);
  assert.equal(messages[2].timestampUs, 60000);
  assert.equal(messages[2].samples.length, 320);
});

import { Worker } from "node:worker_threads";
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createAvioflow, extractAudio, decodeAudio } from "avioflow-wasm";
import { mountInput, mountOutput } from "../src/file-io.js";

const av = await createAvioflow();
const { FS } = av;
const stats = () => ({ readCalls: 0, bytesRead: 0, bytesWritten: 0, seeks: 0 });
const noop = () => {};

// A synchronous slice source with the same interface as FileReaderSync in a worker.
globalThis.FileReaderSync = class {
  readAsArrayBuffer(slice) {
    return slice;
  }
};

test("read-ahead grows on sequential data and resets after a large seek", () => {
  const io = stats();
  const size = 3 * 1024 ** 3;
  const input = {
    size,
    slice: (start, end) =>
      new Uint8Array(Math.min(size, end) - start).fill(
        start > 2 ** 31 ? 13 : 7,
      ),
  };
  mountInput(FS, "/large", input, io, noop);
  const file = FS.open("/large", "r");
  const out = new Uint8Array(32768);
  for (let i = 0; i < 128; i++)
    assert.equal(FS.read(file, out, 0, out.length), out.length);
  assert.equal(out[0], 7);
  assert(io.readCalls < 20);
  const before = io.bytesRead;
  FS.llseek(file, size - 8000, 0);
  assert.equal(FS.read(file, out, 0, 300), 300);
  assert.equal(out[0], 13);
  assert.equal(io.seeks, 1);
  assert.equal(io.bytesRead - before, 4096);
  FS.close(file);
});

test("seekable output supports short writes and WAV header updates", () => {
  const src = readFileSync(
    new URL("../../public/wavs/zh-s16.wav", import.meta.url),
  );
  const data = new Uint8Array(src.length + 1024);
  const io = stats();
  mountInput(
    FS,
    "/input.wav",
    { size: src.length, slice: (p, q) => src.subarray(p, q) },
    io,
    noop,
  );
  mountOutput(
    FS,
    "/output.wav",
    {
      write(chunk, { at }) {
        const n = Math.min(255, chunk.length);
        data.set(chunk.subarray(0, n), at);
        return n;
      },
    },
    io,
  );
  av.transcodeAudio("/input.wav", "/output.wav", { overwrite: true });
  const size = FS.stat("/output.wav").size;
  assert.equal(new DataView(data.buffer).getUint32(4, true), size - 8);
  assert(io.bytesWritten >= size);
  assert.deepEqual(
    av.loadAudio(data.subarray(0, size)).samples,
    av.loadAudio(src).samples,
  );
});

test("cancellation before startup never creates a worker or output", async () => {
  const source = new Blob();
  const signal = AbortSignal.abort();
  await assert.rejects(extractAudio(source, { signal }), {
    name: "AbortError",
  });
  await assert.rejects(decodeAudio(source, { signal }).next(), {
    name: "AbortError",
  });
});

test("cancelling one file worker leaves the other decoder running", async (t) => {
  const original = globalThis.Worker;
  t.after(() => { globalThis.Worker = original; });
  globalThis.Worker = class extends Worker {
    constructor() {
      super(new URL("./file-worker-node.mjs", import.meta.url));
      this.on("message", (data) => this.onmessage({ data }));
      this.on("error", (error) => this.onerror(error));
    }
  };
  const wav = readFileSync(new URL("../../public/wavs/zh-s16.wav", import.meta.url));
  const controller = new AbortController();
  const a = decodeAudio(wav, { signal: controller.signal });
  const b = decodeAudio(wav);
  const [first, second] = await Promise.all([a.next(), b.next()]);
  assert.deepEqual(first.value.samples, second.value.samples);
  controller.abort();
  await assert.rejects(a.next(), { name: "AbortError" });
  let frames = second.value.frames;
  for await (const frame of b) frames += frame.frames;
  assert.equal(frames, 89472);
});

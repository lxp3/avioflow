// Run the browser file worker with in-memory slices under node:test.
import { parentPort } from "node:worker_threads";

globalThis.self = globalThis;
globalThis.postMessage = (data, list) => parentPort.postMessage(data, list);
globalThis.FileReaderSync = class {
  readAsArrayBuffer(bytes) {
    return bytes.buffer;
  }
};
await import("../src/file-worker.js");
parentPort.on("message", (data) => {
  if (data.inputs) {
    data.inputs = data.inputs.map((bytes) => ({
      size: bytes.byteLength,
      slice: (start, end) => bytes.slice(start, end),
    }));
  }
  self.onmessage({ data });
});

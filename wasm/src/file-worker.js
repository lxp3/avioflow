import { createAvioflow } from "./index.js";
import { mountInput, mountOutput } from "./file-io.js";

let decoder;
let stats;
function sendFrame() {
  const frame = decoder.read();
  if (frame) {
    postMessage({ frame }, [frame.samples.buffer]);
  } else {
    decoder.close();
    decoder = null;
    postMessage({ done: true, stats });
  }
}
async function start({ operation, inputs, output, format, options }) {
  const av = await createAvioflow();
  const begin = performance.now();
  let last = begin;
  stats = {
    inputBytes: 0,
    bytesRead: 0,
    bytesWritten: 0,
    readCalls: 0,
    seeks: 0,
  };
  function report() {
    const now = performance.now();
    if (now - last >= 150) {
      last = now;
      postMessage({ progress: stats });
    }
  }
  const paths = inputs.map((blob, i) => {
    stats.inputBytes += blob.size;
    const suffix = blob.name?.match(/\.[a-z0-9]+$/i)?.[0] ?? "";
    const path = "/input" + i + suffix;
    mountInput(av.FS, path, blob, stats, report);
    return path;
  });
  if (operation === "probe") {
    postMessage({ info: av.probe(paths[0]) });
    return;
  }
  if (operation === "decodeAudio") {
    decoder = new av.AudioDecoder(paths[0], options);
    if (options.start) decoder.seek(options.start);
    sendFrame();
    return;
  }
  const file = await output.createSyncAccessHandle();
  try {
    const path = "/output." + format;
    mountOutput(av.FS, path, file, stats);
    av[operation](...paths, path, { ...options, overwrite: true });
    file.flush();
  } finally {
    file.close();
  }
  stats.elapsedMs = performance.now() - begin;
  stats.wasmMemoryBytes = av.stats().wasmMemoryBytes;
  postMessage({ stats });
}

self.onmessage = async ({ data }) => {
  try {
    if (data === "next") sendFrame();
    else await start(data);
  } catch (e) {
    postMessage({ error: e.message || String(e) });
  }
};

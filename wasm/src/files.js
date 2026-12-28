// One worker per operation lets cancellation interrupt a synchronous FFmpeg call.
function job(signal, onProgress) {
  signal?.throwIfAborted();
  const worker = new Worker(new URL("./file-worker.js", import.meta.url), {
    type: "module",
  });
  let rejectPending;
  function stop() {
    worker.terminate();
    signal?.removeEventListener("abort", stop);
    rejectPending?.(signal?.reason);
  }
  signal?.addEventListener("abort", stop, { once: true });
  return {
    stop,
    request(data) {
      signal?.throwIfAborted();
      return new Promise((resolve, reject) => {
        rejectPending = reject;
        worker.onerror = (e) =>
          reject(new Error(e.message || "Media worker failed"));
        worker.onmessageerror = () =>
          reject(new Error("Invalid media worker response"));
        worker.onmessage = ({ data }) => {
          if (data.progress) {
            try {
              onProgress?.(data.progress);
            } catch (e) {
              reject(e);
            }
          } else if (data.error) reject(new Error(data.error));
          else resolve(data);
        };
        worker.postMessage(data);
      });
    },
  };
}

export async function probe(file, { signal } = {}) {
  const task = job(signal);
  try {
    return (await task.request({ operation: "probe", inputs: [file] })).info;
  } finally {
    task.stop();
  }
}

async function processFile(
  operation,
  inputs,
  fallback,
  { signal, onProgress, output, container, ...options } = {},
) {
  signal?.throwIfAborted();
  const format =
    container ??
    output?.name.match(/\.([a-z0-9]+)$/i)?.[1].toLowerCase() ??
    fallback;
  if (!/^[a-z0-9_]+$/i.test(format)) throw new TypeError("Invalid container");
  options.container =
    format === "m4a" ? "ipod" : format === "mkv" ? "matroska" : format;
  const root = await navigator.storage.getDirectory();
  const name = "avioflow-" + crypto.randomUUID() + "." + format;
  const temp = await root.getFileHandle(name, { create: true });
  let keep = false;
  const close = async () => {
    // Terminating a worker releases its synchronous OPFS lock asynchronously.
    for (let delay = 10; ; delay *= 2) {
      try {
        return await root.removeEntry(name);
      } catch (error) {
        if (error.name === "NotFoundError") return;
        if (error.name !== "NoModificationAllowedError" || delay > 1000)
          throw error;
        await new Promise((resolve) => setTimeout(resolve, delay));
      }
    }
  };
  try {
    const task = job(signal, onProgress);
    let result;
    try {
      result = await task.request({
        operation,
        inputs,
        output: temp,
        format,
        options,
      });
    } finally {
      task.stop();
    }
    const { stats } = result;
    onProgress?.(stats);
    signal?.throwIfAborted();
    const file = await temp.getFile();
    if (output) {
      await file.stream().pipeTo(await output.createWritable(), { signal });
      return { file: await output.getFile(), stats, close };
    }
    keep = true;
    return { file, stats, close };
  } finally {
    if (!keep) await close();
  }
}

export function extractAudio(file, options) {
  return processFile("extractAudio", [file], "m4a", options);
}
export function transcodeAudio(file, options) {
  return processFile("transcodeAudio", [file], "wav", options);
}
export function replaceAudio(video, audio, options) {
  return processFile("replaceAudio", [video, audio], "mp4", options);
}
export function appendAudio(video, audio, options) {
  return processFile("appendAudio", [video, audio], "mkv", options);
}

export async function* decodeAudio(
  file,
  { signal, onProgress, frameMs, ...options } = {},
) {
  if (
    frameMs !== undefined &&
    (!Number.isInteger(frameMs) || frameMs < 1 || frameMs > 1000)
  )
    throw new RangeError("Invalid frameMs");
  const task = job(signal, onProgress);
  let pending,
    filled = 0;
  try {
    let message = { operation: "decodeAudio", inputs: [file], options };
    while (true) {
      const { frame, done, stats } = await task.request(message);
      if (done) {
        onProgress?.(stats);
        if (filled)
          yield {
            ...pending,
            frames: filled / pending.channels,
            samples: pending.samples.subarray(0, filled),
          };
        return;
      }
      message = "next";
      if (!frameMs) {
        yield frame;
        continue;
      }
      let offset = 0;
      while (offset < frame.samples.length) {
        if (!pending) {
          const frames = Math.max(
            1,
            Math.round((frame.sampleRate * frameMs) / 1000),
          );
          if (
            frames * frame.channels >
            0x7fffffff / frame.samples.BYTES_PER_ELEMENT
          )
            throw new RangeError("PCM frame too large");
          pending = {
            ...frame,
            frames,
            samples: new frame.samples.constructor(frames * frame.channels),
          };
        }
        const count = Math.min(
          pending.samples.length - filled,
          frame.samples.length - offset,
        );
        pending.samples.set(
          frame.samples.subarray(offset, offset + count),
          filled,
        );
        filled += count;
        offset += count;
        if (filled === pending.samples.length) {
          yield pending;
          signal?.throwIfAborted();
          pending = null;
          filled = 0;
        }
      }
    }
  } finally {
    task.stop();
  }
}

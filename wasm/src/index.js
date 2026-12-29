import factory from "../dist/avioflow.js";
export {
  probe,
  decodeAudio,
  extractAudio,
  transcodeAudio,
  replaceAudio,
  appendAudio,
} from "./files.js";
export { AudioCapture } from "./capture.js";

const formats = [
  null,
  Uint8Array,
  Int16Array,
  Int32Array,
  Float32Array,
  Float64Array,
  BigInt64Array,
];
const names = ["auto", "u8", "s16", "s32", "f32", "f64", "s64"];

function options(o = {}) {
  const type = names.indexOf(o.dtype ?? "auto");
  if (type < 0) throw new TypeError("Unsupported PCM dtype");
  for (const key of [
    "channels",
    "sampleRate",
    "inputChannels",
    "inputSampleRate",
    "streamIndex",
    "bitRate",
    "compressionLevel",
  ]) {
    const v = o[key];
    if (v !== undefined && (!Number.isInteger(v) || v < 0 || v > 2147483647))
      throw new RangeError(key);
  }
  const opts = o.codecOptions;
  if (opts !== undefined && (
    !opts || typeof opts !== "object" || Array.isArray(opts) ||
    Object.values(opts).some((v) => typeof v !== "string")
  )) throw new TypeError("codecOptions must map names to strings");
  return { ...o, type };
}

function bytes(input) {
  if (input instanceof ArrayBuffer) return new Uint8Array(input);
  if (!ArrayBuffer.isView(input)) throw new TypeError("Expected binary input");
  return new Uint8Array(input.buffer, input.byteOffset, input.byteLength);
}

function pcm({ samples, sampleRate, channels = 1 }) {
  const type = formats.findIndex((t) => t && samples instanceof t);
  if (type < 1) throw new TypeError("Expected PCM TypedArray");
  if (
    !Number.isInteger(sampleRate) ||
    sampleRate <= 0 ||
    sampleRate > 2147483647 ||
    !Number.isInteger(channels) ||
    channels < 1 ||
    channels > 64
  )
    throw new RangeError("Invalid sampleRate or channels");
  return { data: bytes(samples), type, sampleRate, channels };
}

function audio(block) {
  if (block == null) return block;
  const { data, type, frames, channels, sampleRate } = block;
  return {
    samples: new formats[type](data.buffer),
    frames,
    channels,
    sampleRate,
  };
}

export async function createAvioflow(config) {
  const m = await factory(config);
  function call(fn) {
    try {
      return fn();
    } catch (e) {
      if (typeof e !== "number") throw e;
      try {
        throw new Error(m.getExceptionMessage(e)[1]);
      } finally {
        m.decrementExceptionRefcount(e);
      }
    }
  }
  class Handle {
    constructor(handle) {
      this.handle = handle;
    }
    close() {
      this.handle?.delete();
      this.handle = null;
    }
  }
  class AudioDecoder extends Handle {
    constructor(source, opts) {
      const src =
        source === null || typeof source === "string" ? source : bytes(source);
      super(call(() => new m.Decoder(src, options(opts))));
    }
    static stream(opts) {
      return new AudioDecoder(null, opts);
    }
    feed(data) {
      call(() => this.handle.feed(bytes(data)));
    }
    finishInput() {
      call(() => this.handle.finishInput());
    }
    seek(seconds) {
      call(() => this.handle.seek(seconds));
    }
    read() {
      return audio(call(() => this.handle.read()));
    }
    readAll(stop = 0) {
      return audio(call(() => this.handle.readAll(stop)));
    }
    info() {
      return call(() => this.handle.info());
    }
  }
  class AudioEncoder extends Handle {
    constructor(path = null, opts) {
      super(call(() => new m.Encoder(path, options(opts))));
    }
    write(frame) {
      call(() => this.handle.write(pcm(frame)));
    }
    finish() {
      call(() => this.handle.finish());
    }
    bytes() {
      return call(() => this.handle.bytes());
    }
  }
  class AudioConverter extends Handle {
    constructor(opts) {
      super(call(() => new m.Converter(options(opts))));
    }
    process(frame) {
      return audio(call(() => this.handle.process(pcm(frame))));
    }
    finish() {
      return audio(call(() => this.handle.finish()));
    }
  }
  function loadAudio(source, opts = {}) {
    const decoder = new AudioDecoder(source, opts);
    try {
      if (opts.start) decoder.seek(opts.start);
      return decoder.readAll(opts.stop);
    } finally {
      decoder.close();
    }
  }
  function saveAudio(path, frame, opts) {
    const encoder = new AudioEncoder(path, opts);
    try {
      encoder.write(frame);
      encoder.finish();
      if (path === null) return encoder.bytes();
    } finally {
      encoder.close();
    }
  }
  return {
    FS: m.FS,
    AudioDecoder,
    AudioEncoder,
    AudioConverter,
    loadAudio,
    saveAudio,
    convertAudio: (frame, opts) =>
      audio(call(() => m.convert(pcm(frame), options(opts)))),
    probe: (path) => call(() => m.probe(path)),
    extractAudio: (src, dst, opts) =>
      call(() => m.extract(src, dst, options(opts))),
    transcodeAudio: (src, dst, opts) =>
      call(() => m.transcode(src, dst, options(opts))),
    replaceAudio: (video, src, dst, opts) =>
      call(() => m.replace(video, src, dst, options(opts))),
    appendAudio: (video, src, dst, opts) =>
      call(() => m.append(video, src, dst, options(opts))),
    stats: m.stats,
    setLogLevel: m.setLogLevel,
    capabilities: (kind) =>
      call(() =>
        m.capabilities(
          ["decoders", "encoders", "demuxers", "muxers"].indexOf(kind),
        ),
      ),
  };
}

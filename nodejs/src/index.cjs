"use strict";

if (!(Number(process.versions.napi) >= 8)) {
  throw new Error("avioflow requires Node-API 8 or later");
}
const platform = process.platform + "-" + process.arch;
const binding = process.env.AVIOFLOW_BINDINGS_PATH || "@lxp3/" + platform;
let native;
try {
  native = require(binding);
} catch (error) {
  throw new Error(
    "Cannot load avioflow for " + platform + ": " + error.message,
  );
}

class AudioDecoder {
  constructor(source, options) {
    Object.assign(this, native.AudioDecoder(source, options));
  }
  static stream(options) {
    return new AudioDecoder(null, options);
  }
}
class AudioEncoder {
  constructor(path = null, options) {
    Object.assign(this, native.AudioEncoder(path, options));
  }
}
class AudioConverter {
  constructor(options) {
    Object.assign(this, native.AudioConverter(options));
  }
}

function loadAudio(source, options = {}) {
  const decoder = new AudioDecoder(source, options);
  try {
    if (options.start !== undefined) decoder.seek(options.start);
    return decoder.readAll(options.stop);
  } finally {
    decoder.close();
  }
}

function saveAudio(path, audio, options) {
  const encoder = new AudioEncoder(path, options);
  try {
    encoder.write(audio);
    encoder.finish();
    if (path === null) return encoder.bytes();
  } finally {
    encoder.close();
  }
}

module.exports = {
  ...native,
  AudioDecoder,
  AudioEncoder,
  AudioConverter,
  loadAudio,
  saveAudio,
};

// The worklet owns the bounded queue. Only a requested block crosses the port.
export class AudioCapture {
  static system(opts) {
    return open(true, opts);
  }
  static microphone(opts) {
    return open(false, opts);
  }
  static async devices() {
    return (await navigator.mediaDevices.enumerateDevices())
      .filter((d) => d.kind === "audioinput")
      .map((d) => ({ id: d.deviceId, name: d.label }));
  }
  constructor(context, stream, node) {
    this.context = context;
    this.stream = stream;
    this.node = node;
    this.last = {
      timestampUs: 0,
      droppedFrames: 0,
      sourceRate: context.sampleRate,
    };
    node.port.onmessage = ({ data }) => {
      if (!this.pending) return;
      const { samples, timestampUs, droppedFrames } = data;
      this.last = {
        timestampUs,
        droppedFrames,
        sourceRate: context.sampleRate,
      };
      this.pending.resolve({
        samples,
        sampleRate: context.sampleRate,
        channels: 1,
        frames: samples.length,
      });
      this.pending = null;
    };
    node.onprocessorerror = () => {
      this.failure = new Error("Audio worklet failed");
      this.stop();
    };
    for (const track of stream.getTracks())
      track.addEventListener("ended", () => this.stop(), { once: true });
  }
  read() {
    if (this.failure) return Promise.reject(this.failure);
    if (this.closed) return Promise.resolve(null);
    if (this.pending)
      return Promise.reject(new Error("Capture already has a reader"));
    return new Promise((resolve, reject) => {
      this.pending = { resolve, reject };
      this.node.port.postMessage("read");
    });
  }
  info() {
    return { ...this.last };
  }
  stop() {
    if (this.closed) return this.closed;
    this.node.port.close();
    this.node.disconnect();
    for (const track of this.stream.getTracks()) track.stop();
    if (this.failure) this.pending?.reject(this.failure);
    else this.pending?.resolve(null);
    this.pending = null;
    this.closed = this.context.close();
    return this.closed;
  }
}

async function open(
  system,
  { deviceId, sampleRate = 16000, frameMs = 20, bufferMs = 500 } = {},
) {
  const devices = globalThis.navigator?.mediaDevices;
  if (
    !devices?.[system ? "getDisplayMedia" : "getUserMedia"] ||
    !globalThis.AudioWorkletNode
  )
    throw new Error(
      "Audio capture requires a secure browser context with MediaDevices and AudioWorklet",
    );
  if (
    ![frameMs, bufferMs, sampleRate].every(Number.isInteger) ||
    frameMs < 1 ||
    frameMs > 1000 ||
    bufferMs < frameMs ||
    bufferMs > 10000 ||
    sampleRate < 8000 ||
    sampleRate > 96000
  )
    throw new RangeError("Invalid capture format or buffer duration");
  const stream = system
    ? await devices.getDisplayMedia({
        video: true,
        audio: true,
        systemAudio: "include",
      })
    : await devices.getUserMedia({
        audio: deviceId ? { deviceId: { exact: deviceId } } : true,
      });
  let context;
  try {
    if (!stream.getAudioTracks().length)
      throw new Error("The shared source has no audio track");
    context = new AudioContext({ sampleRate });
    await context.audioWorklet.addModule(
      new URL("./worklet.js", import.meta.url),
    );
    const node = new AudioWorkletNode(context, "avioflow-capture", {
      channelCount: 1,
      channelCountMode: "explicit",
      numberOfOutputs: 0,
      processorOptions: { frameMs, bufferMs },
    });
    context.createMediaStreamSource(stream).connect(node);
    await context.resume();
    if (stream.getTracks().some((t) => t.readyState === "ended"))
      throw new Error("Capture ended during startup");
    return new AudioCapture(context, stream, node);
  } catch (e) {
    for (const track of stream.getTracks()) track.stop();
    await context?.close();
    throw e;
  }
}

class CaptureProcessor extends AudioWorkletProcessor {
  constructor({ processorOptions: { frameMs, bufferMs } }) {
    super();
    this.frames = Math.round((sampleRate * frameMs) / 1000);
    this.ring = new Float32Array(Math.ceil((sampleRate * bufferMs) / 1000));
    this.start = this.end = this.dropped = 0;
    this.port.onmessage = () => {
      this.requested = true;
      this.send();
    };
  }
  send() {
    if (!this.requested || this.end - this.start < this.frames) return;
    const timestampUs = Math.round((this.start * 1e6) / sampleRate);
    const samples = new Float32Array(this.frames);
    for (let i = 0; i < samples.length; i++)
      samples[i] = this.ring[this.start++ % this.ring.length];
    this.port.postMessage(
      { samples, timestampUs, droppedFrames: this.dropped },
      [samples.buffer],
    );
    this.requested = false;
  }
  process(inputs) {
    const input = inputs[0][0];
    if (!input) return true;
    for (let i = 0; i < input.length; i++) {
      if (this.end - this.start === this.ring.length) {
        this.start++;
        this.dropped++;
      }
      this.ring[this.end++ % this.ring.length] = input[i];
      if (this.requested && this.end - this.start === this.frames) this.send();
    }
    return true;
  }
}
registerProcessor("avioflow-capture", CaptureProcessor);

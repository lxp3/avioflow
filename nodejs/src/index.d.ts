export type SampleType = "auto" | "u8" | "s16" | "s32" | "s64" | "f32" | "f64";
export type Samples =
  | Uint8Array
  | Int16Array
  | Int32Array
  | BigInt64Array
  | Float32Array
  | Float64Array;
export type Binary = ArrayBuffer | Uint8Array;
export interface PCM {
  samples: Samples;
  sampleRate: number;
  channels?: number;
}
export interface Audio extends PCM {
  channels: number;
  frames: number;
}
export interface AudioFormat {
  dtype?: SampleType;
  sampleRate?: number;
  channels?: number;
}
export interface DecodeOptions extends AudioFormat {
  inputFormat?: string;
  inputSampleRate?: number;
  inputChannels?: number;
  streamIndex?: number;
}
export interface EncodeOptions extends AudioFormat {
  codec?: string;
  container?: string;
  bitRate?: number;
  compressionLevel?: number;
  codecOptions?: Record<string, string>;
  overwrite?: boolean;
}
export interface TrackOptions extends EncodeOptions {
  streamIndex?: number;
}
export interface StreamInfo {
  index: number;
  mediaType: string;
  codec: string;
  language: string;
  isDefault: boolean;
  sampleRate: number;
  channels: number;
  bitRate: number;
  duration: number;
}
export interface MediaInfo {
  container: string;
  duration: number;
  streams: StreamInfo[];
}
export interface AudioDecoder {
  info(): MediaInfo;
  seek(seconds: number): void;
  /** undefined requests more input, null marks EOF. */
  read(): Audio | undefined | null;
  readAll(stop?: number): Audio;
  feed(chunk: Binary): void;
  finishInput(): void;
  close(): void;
}
export interface AudioEncoder {
  write(frame: PCM): void;
  finish(): void;
  bytes(): Uint8Array;
  close(): void;
}
export interface AudioConverter {
  process(frame: PCM): Audio;
  finish(): Audio | null;
  close(): void;
}
export interface Avioflow {
  AudioDecoder: {
    new (source: string | Binary, options?: DecodeOptions): AudioDecoder;
    stream(options: DecodeOptions & { inputFormat: string }): AudioDecoder;
  };
  AudioEncoder: new (
    path?: string | null,
    options?: EncodeOptions,
  ) => AudioEncoder;
  AudioConverter: new (options?: AudioFormat) => AudioConverter;
  loadAudio(
    source: string | Binary,
    options?: DecodeOptions & { start?: number; stop?: number },
  ): Audio;
  convertAudio(audio: PCM, options: AudioFormat): Audio;
  saveAudio(path: null, audio: PCM, options?: EncodeOptions): Uint8Array;
  saveAudio(path: string, audio: PCM, options?: EncodeOptions): void;
  probe(path: string): MediaInfo;
  transcodeAudio(source: string, output: string, options?: EncodeOptions): void;
  extractAudio(source: string, output: string, options?: TrackOptions): void;
  replaceAudio(
    video: string,
    audio: string,
    output: string,
    options?: TrackOptions,
  ): void;
  appendAudio(
    video: string,
    audio: string,
    output: string,
    options?: TrackOptions,
  ): void;
  capabilities(
    kind: "decoders" | "encoders" | "demuxers" | "muxers",
  ): Record<string, string>;
}

declare const av: Avioflow;
export default av;
export declare const AudioDecoder: Avioflow["AudioDecoder"];
export declare const AudioEncoder: Avioflow["AudioEncoder"];
export declare const AudioConverter: Avioflow["AudioConverter"];
export declare const probe: Avioflow["probe"];
export declare const loadAudio: Avioflow["loadAudio"];
export declare const saveAudio: Avioflow["saveAudio"];
export declare const convertAudio: Avioflow["convertAudio"];
export declare const transcodeAudio: Avioflow["transcodeAudio"];
export declare const extractAudio: Avioflow["extractAudio"];
export declare const replaceAudio: Avioflow["replaceAudio"];
export declare const appendAudio: Avioflow["appendAudio"];
export declare const capabilities: Avioflow["capabilities"];

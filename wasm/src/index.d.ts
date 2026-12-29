export type SampleType = "auto" | "u8" | "s16" | "s32" | "s64" | "f32" | "f64";
export type Samples =
  | Uint8Array
  | Int16Array
  | Int32Array
  | BigInt64Array
  | Float32Array
  | Float64Array;
export type Binary = ArrayBuffer | ArrayBufferView;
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
  FS: {
    writeFile(path: string, data: Uint8Array): void;
    readFile(path: string): Uint8Array;
    unlink(path: string): void;
    mkdir(path: string): void;
    mount(type: unknown, options: object, path: string): unknown;
    unmount(path: string): void;
    filesystems: Record<string, unknown>;
  };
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
  setLogLevel(level: number): void;
  stats(): {
    wasmMemoryBytes: number;
    buffersCreated: number;
    pcmBytesCopied: number;
    conversionCalls: number;
  };
}
export function createAvioflow(config?: {
  locateFile?: (name: string, prefix: string) => string;
  wasmBinary?: Uint8Array;
  printErr?: (text: string) => void;
}): Promise<Avioflow>;

export interface CaptureOptions {
  sampleRate?: number;
  frameMs?: number;
  bufferMs?: number;
}
export class AudioCapture {
  private constructor();
  static devices(): Promise<{ id: string; name: string }[]>;
  static system(options?: CaptureOptions): Promise<AudioCapture>;
  static microphone(
    options?: CaptureOptions & { deviceId?: string },
  ): Promise<AudioCapture>;
  read(): Promise<(Audio & { samples: Float32Array }) | null>;
  info(): { timestampUs: number; droppedFrames: number; sourceRate: number };
  stop(): Promise<void>;
}

export interface FileProgress {
  inputBytes: number;
  bytesRead: number;
  bytesWritten: number;
  readCalls: number;
  seeks: number;
}
export interface FileOptions {
  signal?: AbortSignal;
  onProgress?: (progress: FileProgress) => void;
}
export interface FileOutput extends FileOptions {
  output?: FileSystemFileHandle;
}
export interface FileResult {
  file: File;
  stats: FileProgress & { elapsedMs: number; wasmMemoryBytes: number };
  /** Release temporary OPFS storage. Leaves a supplied destination intact. */
  close(): Promise<void>;
}
export function probe(
  file: Blob,
  options?: { signal?: AbortSignal },
): Promise<MediaInfo>;
export function decodeAudio(
  file: Blob,
  options?: DecodeOptions & FileOptions & { start?: number; frameMs?: number },
): AsyncGenerator<Audio>;
export function extractAudio(
  file: Blob,
  options?: Omit<TrackOptions, "overwrite"> & FileOutput,
): Promise<FileResult>;
export function transcodeAudio(
  file: Blob,
  options?: Omit<EncodeOptions, "overwrite"> & FileOutput,
): Promise<FileResult>;
export function replaceAudio(
  video: Blob,
  audio: Blob,
  options?: Omit<TrackOptions, "overwrite"> & FileOutput,
): Promise<FileResult>;
export function appendAudio(
  video: Blob,
  audio: Blob,
  options?: Omit<TrackOptions, "overwrite"> & FileOutput,
): Promise<FileResult>;

package io.github.lxp3.avioflow;

import java.util.Objects;

public final class AudioDecoder extends NativeHandle {
    static { NativeLibraryLoader.load(); }
    public static final class NeedInputException extends AvioflowException {
        public NeedInputException(String message) { super(message); }
    }

    private AudioDecoder(long handle) { super(handle); }
    public AudioDecoder(String path, DecodeOptions options) {
        this(open(Objects.requireNonNull(path), null, options));
    }
    public static AudioDecoder memory(byte[] data, DecodeOptions options) {
        return new AudioDecoder(open(null, Objects.requireNonNull(data), options));
    }
    public static AudioDecoder stream(DecodeOptions options) {
        return new AudioDecoder(open(null, null, options));
    }
    public void feed(byte[] data) { use(h -> { push(h, Objects.requireNonNull(data)); return null; }); }
    public void finishInput() { use(h -> { push(h, null); return null; }); }
    public void seek(double seconds) { use(h -> { position(h, seconds); return null; }); }
    public Metadata info() { return use(AudioDecoder::metadata); }
    /** Returns null at EOF. Throws NeedInputException when another input block is needed. */
    public Audio read() { return use(h -> decode(h, false, 0)); }
    public Audio readAll() { return readAll(0); }
    public Audio readAll(double stop) { return use(h -> decode(h, true, stop)); }

    private static native long open(String path, byte[] data, DecodeOptions options);
    private static native void push(long handle, byte[] data);
    private static native void position(long handle, double seconds);
    private static native Metadata metadata(long handle);
    private static native Audio decode(long handle, boolean all, double stop);
    @Override native void free(long handle);
}

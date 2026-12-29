package io.github.lxp3.avioflow;

public final class AudioEncoder extends NativeHandle {
    static { NativeLibraryLoader.load(); }
    public AudioEncoder(String path, EncodeOptions options) {
        super(open(path, options, options.pairs()));
    }
    public static AudioEncoder memory(EncodeOptions options) { return new AudioEncoder(null, options); }
    public void write(Audio audio) { use(h -> { encode(h, audio); return null; }); }
    public void finish() { use(h -> { flush(h); return null; }); }
    public byte[] bytes() { return use(AudioEncoder::output); }

    private static native long open(String path, EncodeOptions options, String[] pairs);
    private static native void encode(long handle, Audio audio);
    private static native void flush(long handle);
    private static native byte[] output(long handle);
    @Override native void free(long handle);
}

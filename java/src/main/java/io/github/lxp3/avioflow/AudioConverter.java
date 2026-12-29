package io.github.lxp3.avioflow;

public final class AudioConverter extends NativeHandle {
    static { NativeLibraryLoader.load(); }
    public AudioConverter(AudioFormat target) { super(open(target)); }
    public Audio process(Audio audio) { return use(h -> convert(h, audio)); }
    public Audio finish() { return use(AudioConverter::flush); }

    private static native long open(AudioFormat target);
    private static native Audio convert(long handle, Audio audio);
    private static native Audio flush(long handle);
    @Override native void free(long handle);
}

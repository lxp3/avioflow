package io.github.lxp3.avioflow;

public final class Avioflow {
    static { NativeLibraryLoader.load(); }
    private Avioflow() {}

    public static Audio loadAudio(String path) { return loadAudio(path, new DecodeOptions()); }
    public static Audio loadAudio(String path, DecodeOptions options) {
        try (AudioDecoder d = new AudioDecoder(path, options)) { return d.readAll(); }
    }
    public static void saveAudio(String path, Audio audio, EncodeOptions options) {
        try (AudioEncoder e = new AudioEncoder(java.util.Objects.requireNonNull(path), options)) {
            e.write(audio);
            e.finish();
        }
    }
    public static native Metadata probe(String path);
    public static native Audio convertAudio(Audio audio, AudioFormat target);
}

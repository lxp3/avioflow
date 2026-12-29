package io.github.lxp3.avioflow;

/** Interleaved PCM in native byte order. */
public final class Audio {
    public final byte[] data;
    public final AudioFormat format;
    public final int frames;

    public Audio(byte[] data, AudioFormat format) {
        int stride = format.channels * format.dtype.bytes;
        if (format.channels < 1 || format.channels > 64 || format.sampleRate < 1 ||
                stride == 0 || data.length % stride != 0)
            throw new IllegalArgumentException("invalid PCM format or length");
        this.data = data;
        this.format = format;
        this.frames = data.length / stride;
    }
}

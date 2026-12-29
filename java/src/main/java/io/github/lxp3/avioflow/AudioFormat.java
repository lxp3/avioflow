package io.github.lxp3.avioflow;

public final class AudioFormat {
    public enum Dtype {
        AUTO(0), U8(1), S16(2), S32(4), F32(4), F64(8), S64(8);
        final int bytes;
        Dtype(int bytes) { this.bytes = bytes; }
    }
    public static final AudioFormat AUTO = new AudioFormat(Dtype.AUTO, 0, 0);
    public final Dtype dtype;
    public final int sampleRate, channels;
    public final long channelMask;

    public AudioFormat(Dtype dtype, int sampleRate, int channels) {
        this(dtype.ordinal(), sampleRate, channels, 0);
    }
    AudioFormat(int type, int sampleRate, int channels, long mask) {
        this.dtype = Dtype.values()[type];
        this.sampleRate = sampleRate;
        this.channels = channels;
        this.channelMask = mask;
    }
    int type() { return dtype.ordinal(); }
}

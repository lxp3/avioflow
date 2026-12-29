package io.github.lxp3.avioflow;

public final class StreamInfo {
    public final int index, sampleRate, channels;
    public final boolean isDefault;
    public final String mediaType, codec, language;
    public final long bitRate;
    public final double duration;

    StreamInfo(int index, boolean isDefault, String mediaType, String codec, String language,
               int sampleRate, int channels, long bitRate, double duration) {
        this.index = index;
        this.isDefault = isDefault;
        this.mediaType = mediaType;
        this.codec = codec;
        this.language = language;
        this.sampleRate = sampleRate;
        this.channels = channels;
        this.bitRate = bitRate;
        this.duration = duration;
    }
}

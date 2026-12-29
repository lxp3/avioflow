package io.github.lxp3.avioflow;

public final class Metadata {
    public final String container;
    public final double duration;
    public final StreamInfo[] streams;

    Metadata(String container, double duration, StreamInfo[] streams) {
        this.container = container;
        this.duration = duration;
        this.streams = streams;
    }
}


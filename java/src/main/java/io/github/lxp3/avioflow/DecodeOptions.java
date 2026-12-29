package io.github.lxp3.avioflow;

public final class DecodeOptions {
    public AudioFormat output = AudioFormat.AUTO;
    public String inputFormat = "";
    public int inputSampleRate, inputChannels;
    public int streamIndex = -1;
}

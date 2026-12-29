package io.github.lxp3.avioflow;

import java.util.LinkedHashMap;
import java.util.Map;

public final class EncodeOptions {
    public AudioFormat output = AudioFormat.AUTO;
    public String codec = "", container = "";
    public long bitRate;
    public boolean overwrite;
    public int compressionLevel = -1;
    public final Map<String, String> codecOptions = new LinkedHashMap<>();

    String[] pairs() {
        String[] result = new String[codecOptions.size() * 2];
        int i = 0;
        for (Map.Entry<String, String> item : codecOptions.entrySet()) {
            result[i++] = item.getKey();
            result[i++] = item.getValue();
        }
        return result;
    }
}

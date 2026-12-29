package io.github.lxp3.avioflow;

import java.nio.file.Path;
import java.util.concurrent.*;
import java.util.ArrayList;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import static org.junit.jupiter.api.Assertions.*;

class AvioflowTest {
    private static final String WAV = System.getProperty("avioflow.test.audio");
    @Test void parallel() throws Exception {
        ExecutorService pool = Executors.newFixedThreadPool(4);
        CyclicBarrier start = new CyclicBarrier(4);
        try {
            ArrayList<Future<Audio>> jobs = new ArrayList<>();
            for (int i = 0; i < 4; i++) {
                jobs.add(pool.submit(() -> {
                    start.await(10, TimeUnit.SECONDS);
                    Audio a = Avioflow.loadAudio(WAV);
                    EncodeOptions options = new EncodeOptions();
                    options.container = "flac";
                    try (AudioEncoder e = AudioEncoder.memory(options)) {
                        e.write(a);
                        e.finish();
                        try (AudioDecoder d = AudioDecoder.memory(e.bytes(), new DecodeOptions())) {
                            assertEquals(16000, d.info().streams[0].sampleRate);
                            assertArrayEquals(a.data, d.readAll().data);
                            d.seek(0);
                            return d.readAll(0.1);
                        }
                    }
                }));
            }
            for (Future<Audio> job : jobs) assertEquals(1600, job.get(20, TimeUnit.SECONDS).frames);
        } finally {
            pool.shutdownNow();
        }
    }

    @Test void stream() {
        DecodeOptions opts = new DecodeOptions();
        opts.inputFormat = "s16le";
        opts.inputSampleRate = 16000;
        opts.inputChannels = 1;
        AudioDecoder d = AudioDecoder.stream(opts);
        try (AudioDecoder decoder = d;
             AudioConverter c = new AudioConverter(new AudioFormat(AudioFormat.Dtype.S16, 8000, 1))) {
            assertThrows(AudioDecoder.NeedInputException.class, decoder::read);
            decoder.feed(new byte[320]);
            decoder.finishInput();
            Audio frame = decoder.read();
            assertEquals(160, frame.frames);
            assertNull(decoder.read());
            assertEquals(80, c.process(frame).frames + c.finish().frames);
            assertNull(c.finish());
            decoder.use(h -> {
                CompletableFuture.runAsync(() -> {
                    assertThrows(IllegalStateException.class, decoder::close);
                    assertThrows(IllegalStateException.class, decoder::read);
                }).join();
                return null;
            });
        }
        d.close();
        assertThrows(IllegalStateException.class, d::read);
    }

    @Test void formats(@TempDir Path dir) {
        Audio a = Avioflow.loadAudio(WAV);
        assertEquals(89472, a.frames);
        assertEquals(16000, Avioflow.probe(WAV).streams[0].sampleRate);
        for (AudioFormat.Dtype type : AudioFormat.Dtype.values()) {
            Audio b = Avioflow.convertAudio(a, new AudioFormat(type, 0, 0));
            assertEquals(a.frames, b.frames);
            if (type != AudioFormat.Dtype.AUTO) assertEquals(type, b.format.dtype);
        }
        String path = dir.resolve("音频🎵.wav").toString();
        EncodeOptions options = new EncodeOptions();
        Avioflow.saveAudio(path, a, options);
        assertArrayEquals(a.data, Avioflow.loadAudio(path).data);
        options.compressionLevel = -2;
        assertThrows(AvioflowException.class, () -> AudioEncoder.memory(options));
        options.compressionLevel = -1;
        options.codecOptions.put("bad", "1");
        assertThrows(AvioflowException.class, () -> AudioEncoder.memory(options));
    }
}


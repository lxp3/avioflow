package avioflow

import (
	"bytes"
	"io"
	"path/filepath"
	"strings"
	"testing"
)

const wav = "../public/wavs/zh-s16.wav"

func TestAudio(t *testing.T) {
	for i := 0; i < 4; i++ {
		t.Run("worker", func(t *testing.T) {
			t.Parallel()
			key := strings.ReplaceAll(t.Name(), "/", "_")
			_, err := MemoryEncoder(EncodeOptions{CodecOptions: map[string]string{key: "1"}})
			if err == nil || !strings.Contains(err.Error(), key) {
				t.Fatalf("wrong error for %s: %v", key, err)
			}
			a, err := LoadAudio(wav, DecodeOptions{})
			if err != nil || a.Frames() != 89472 {
				t.Fatal(err)
			}
			m, err := Probe(wav)
			if err != nil || len(m.Streams) != 1 {
				t.Fatal(err)
			}
			for f := U8; f <= S64; f++ {
				b, err := ConvertAudio(a, Format{Dtype: f})
				if err != nil || b.Frames() != a.Frames() || b.Dtype != f {
					t.Fatal(f, err)
				}
			}
			e, err := MemoryEncoder(EncodeOptions{Container: "flac"})
			if err != nil {
				t.Fatal(err)
			}
			defer e.Close()
			if err = e.Write(a); err != nil {
				t.Fatal(err)
			}
			if err = e.Finish(); err != nil {
				t.Fatal(err)
			}
			data, err := e.Bytes()
			if err != nil {
				t.Fatal(err)
			}
			d, err := MemoryDecoder(data, DecodeOptions{})
			if err != nil {
				t.Fatal(err)
			}
			defer d.Close()
			b, err := d.ReadAll(0)
			if err != nil || !bytes.Equal(a.Data, b.Data) {
				t.Fatal(err)
			}
			if err = SaveAudio(filepath.Join(t.TempDir(), "out.wav"), a, EncodeOptions{}); err != nil {
				t.Fatal(err)
			}
		})
	}
}

func TestStream(t *testing.T) {
	d, err := StreamDecoder(DecodeOptions{InputFormat: "s16le", InputSampleRate: 16000, InputChannels: 1})
	if err != nil {
		t.Fatal(err)
	}
	defer d.Close()
	d.mu.Lock()
	result := make(chan error)
	go func() { result <- d.FinishInput(); result <- d.Close() }()
	first, second := <-result, <-result
	d.mu.Unlock()
	if first != ErrBusy || second != ErrBusy {
		t.Fatal("concurrent finish or close succeeded")
	}
	if _, err = d.ReadFrame(); err != ErrNeedInput {
		t.Fatal(err)
	}
	if err = d.Feed(make([]byte, 320)); err != nil {
		t.Fatal(err)
	}
	if err = d.FinishInput(); err != nil {
		t.Fatal(err)
	}
	a, err := d.ReadFrame()
	if err != nil || a.Frames() != 160 {
		t.Fatal(err)
	}
	if _, err = d.ReadFrame(); err != io.EOF {
		t.Fatal(err)
	}
	c, err := NewConverter(Format{SampleRate: 8000})
	if err != nil {
		t.Fatal(err)
	}
	defer c.Close()
	b, err := c.Process(a)
	if err != nil {
		t.Fatal(err)
	}
	tail, err := c.Finish()
	if err != nil || b.Frames()+tail.Frames() != 80 {
		t.Fatal(err)
	}
	level := int32(-2)
	if _, err = MemoryEncoder(EncodeOptions{CompressionLevel: &level}); err == nil {
		t.Fatal("invalid compression level")
	}
	if err = d.Close(); err != nil {
		t.Fatal(err)
	}
	if _, err = d.ReadFrame(); err != io.ErrClosedPipe {
		t.Fatal(err)
	}
}

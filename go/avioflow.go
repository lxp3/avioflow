// Package avioflow processes interleaved PCM. Use separate instances for parallel
// work. Close each handle after use. Overlapping operations return ErrBusy.
package avioflow

/*
#cgo pkg-config: avioflow
#include "bridge.h"
*/
import "C"

import (
	"errors"
	"io"
	"strings"
	"sync"
	"unsafe"
)

var (
	ErrBusy      = errors.New("avioflow instance is busy")
	ErrNeedInput = errors.New("decoder needs input")
)

type Error struct {
	Code, Native int
	Message      string
}

func (e *Error) Error() string { return e.Message }

func check(r C.Result) error {
	switch r.code {
	case C.AVF_OK:
		return nil
	case C.AVF_EOF:
		return io.EOF
	case C.AVF_NEED_INPUT:
		return ErrNeedInput
	}
	defer C.free(unsafe.Pointer(r.message))
	return &Error{int(r.code), int(r.native), C.GoString(r.message)}
}

type SampleFormat int32

const (
	Auto SampleFormat = iota
	U8
	S16
	S32
	F32
	F64
	S64
)

type Format struct {
	Dtype                SampleFormat
	SampleRate, Channels int32
	ChannelMask          uint64
}

func (f Format) native() C.AvfAudioFormat {
	return C.AvfAudioFormat{dtype: C.int32_t(f.Dtype), layout: C.AVF_LAYOUT_INTERLEAVED, sample_rate: C.int32_t(f.SampleRate), channels: C.int32_t(f.Channels), channel_mask: C.uint64_t(f.ChannelMask)}
}

type Audio struct {
	Format
	Data []byte
}

func (a Audio) stride() int {
	if a.Dtype < U8 || a.Dtype > S64 || a.Channels < 1 || a.Channels > C.AVF_MAX_CHANNELS {
		return 0
	}
	return [...]int{0, 1, 2, 4, 4, 8, 8}[a.Dtype] * int(a.Channels)
}

func (a Audio) Frames() int {
	if n := a.stride(); n > 0 {
		return len(a.Data) / n
	}
	return 0
}

func bytesPtr(b []byte) *C.uint8_t {
	if len(b) == 0 {
		return nil
	}
	return (*C.uint8_t)(&b[0])
}

func copyBytes(p *C.uint8_t, n C.size_t) []byte {
	return append([]byte(nil), unsafe.Slice((*byte)(p), n)...)
}

func audio(b *C.AvfAudioBuffer, err error) (Audio, error) {
	if err != nil {
		return Audio{}, err
	}
	defer C.avf_audio_free(b)
	v := C.avf_audio_view(b)
	f := v.format
	a := Audio{Format: Format{SampleFormat(f.dtype), int32(f.sample_rate), int32(f.channels), uint64(f.channel_mask)}}
	a.Data = copyBytes(v.planes[0], v.plane_bytes[0])
	return a, nil
}

type DecodeOptions struct {
	Output                         Format
	InputFormat                    string
	InputSampleRate, InputChannels int32
	StreamIndex                    *int32
}

type EncodeOptions struct {
	Output           Format
	Codec, Container string
	BitRate          int64
	Overwrite        bool
	CompressionLevel *int32
	CodecOptions     map[string]string
}

type StreamInfo struct {
	Index                      int
	Default                    bool
	MediaType, Codec, Language string
	SampleRate, Channels       int
	BitRate                    int64
	Duration                   float64
}

type MediaInfo struct {
	Container string
	Duration  float64
	Streams   []StreamInfo
}

func metadata(d *C.AvfDecoder, path *C.char) (MediaInfo, error) {
	var p *C.AvfMediaInfo
	if err := check(C.info(d, path, &p)); err != nil {
		return MediaInfo{}, err
	}
	defer C.avf_media_free(p)
	m := MediaInfo{Container: C.GoString(C.avf_media_container(p)), Duration: float64(C.avf_media_duration(p))}
	for i := C.size_t(0); i < C.avf_media_count(p); i++ {
		s := C.avf_media_stream(p, i)
		m.Streams = append(m.Streams, StreamInfo{
			Index: int(s.index), Default: s.is_default != 0, MediaType: C.GoString(s.media_type),
			Codec: C.GoString(s.codec), Language: C.GoString(s.language),
			SampleRate: int(s.sample_rate), Channels: int(s.channels),
			BitRate: int64(s.bit_rate), Duration: float64(s.duration),
		})
	}
	return m, nil
}

func Probe(path string) (MediaInfo, error) {
	if strings.ContainsRune(path, 0) {
		return MediaInfo{}, errors.New("invalid path")
	}
	p := C.CString(path)
	defer C.free(unsafe.Pointer(p))
	return metadata(nil, p)
}

// Copies of a wrapper share the same handle and lock.
type handle[T comparable] struct {
	mu   sync.Mutex
	p    T
	free func(T)
}

func (h *handle[T]) enter() error {
	if h == nil {
		return io.ErrClosedPipe
	}
	if !h.mu.TryLock() {
		return ErrBusy
	}
	var zero T
	if h.p == zero {
		h.mu.Unlock()
		return io.ErrClosedPipe
	}
	return nil
}

func (h *handle[T]) Close() error {
	if h == nil {
		return nil
	}
	if !h.mu.TryLock() {
		return ErrBusy
	}
	defer h.mu.Unlock()
	var zero T
	if h.p != zero {
		h.free(h.p)
		h.p = zero
	}
	return nil
}

type Decoder struct{ *handle[*C.AvfDecoder] }

func OpenDecoder(path string, o DecodeOptions) (*Decoder, error) {
	return decoder(&path, nil, false, o)
}

func MemoryDecoder(data []byte, o DecodeOptions) (*Decoder, error) {
	return decoder(nil, data, false, o)
}

func StreamDecoder(o DecodeOptions) (*Decoder, error) { return decoder(nil, nil, true, o) }

func decoder(path *string, data []byte, stream bool, o DecodeOptions) (*Decoder, error) {
	var name *C.char
	if path != nil {
		if strings.ContainsRune(*path, 0) {
			return nil, errors.New("invalid path")
		}
		name = C.CString(*path)
		defer C.free(unsafe.Pointer(name))
	}
	opts := C.AvfDecodeOptions{output: o.Output.native(), input_sample_rate: C.int32_t(o.InputSampleRate), input_channels: C.int32_t(o.InputChannels)}
	if strings.ContainsRune(o.InputFormat, 0) {
		return nil, errors.New("invalid input format")
	}
	if o.InputFormat != "" {
		opts.input_format = C.CString(o.InputFormat)
		defer C.free(unsafe.Pointer(opts.input_format))
	}
	if o.StreamIndex != nil {
		opts.select_stream = 1
		opts.stream_index = C.int32_t(*o.StreamIndex)
	}
	var p *C.AvfDecoder
	var push C.int
	if stream {
		push = 1
	}
	if err := check(C.openDecoder(name, bytesPtr(data), C.size_t(len(data)), push, &opts, &p)); err != nil {
		return nil, err
	}
	return &Decoder{&handle[*C.AvfDecoder]{p: p, free: func(p *C.AvfDecoder) { C.avf_decoder_free(p) }}}, nil
}

func (d *Decoder) Feed(data []byte) error {
	if err := d.enter(); err != nil {
		return err
	}
	defer d.mu.Unlock()
	return check(C.feed(d.p, bytesPtr(data), C.size_t(len(data))))
}

func (d *Decoder) FinishInput() error {
	if err := d.enter(); err != nil {
		return err
	}
	defer d.mu.Unlock()
	return check(C.finishInput(d.p))
}

func (d *Decoder) SeekSeconds(t float64) error {
	if err := d.enter(); err != nil {
		return err
	}
	defer d.mu.Unlock()
	return check(C.seek(d.p, C.double(t)))
}

func (d *Decoder) Info() (MediaInfo, error) {
	if err := d.enter(); err != nil {
		return MediaInfo{}, err
	}
	defer d.mu.Unlock()
	return metadata(d.p, nil)
}

func (d *Decoder) ReadFrame() (Audio, error) { return d.read(0, 0) }

func (d *Decoder) ReadAll(stop float64) (Audio, error) { return d.read(1, stop) }

func (d *Decoder) read(all C.int, stop float64) (Audio, error) {
	if err := d.enter(); err != nil {
		return Audio{}, err
	}
	defer d.mu.Unlock()
	var b *C.AvfAudioBuffer
	err := check(C.readAudio(d.p, all, C.double(stop), &b))
	return audio(b, err)
}

func LoadAudio(path string, o DecodeOptions) (Audio, error) {
	d, err := OpenDecoder(path, o)
	if err != nil {
		return Audio{}, err
	}
	defer d.Close()
	return d.ReadAll(0)
}

type Encoder struct{ *handle[*C.AvfEncoder] }

func OpenEncoder(path string, o EncodeOptions) (*Encoder, error) {
	if path == "" {
		return nil, errors.New("empty path")
	}
	return encoder(path, o)
}

func MemoryEncoder(o EncodeOptions) (*Encoder, error) { return encoder("", o) }

func encoder(path string, o EncodeOptions) (*Encoder, error) {
	var stringsToFree []*C.char
	defer func() {
		for _, p := range stringsToFree {
			C.free(unsafe.Pointer(p))
		}
	}()
	invalid := false
	text := func(s string) *C.char {
		if strings.ContainsRune(s, 0) {
			invalid = true
		}
		p := C.CString(s)
		stringsToFree = append(stringsToFree, p)
		return p
	}
	var name *C.char
	if path != "" {
		name = text(path)
	}
	opts := C.AvfEncodeOptions{output: o.Output.native(), bit_rate: C.int64_t(o.BitRate), compression_level: -1}
	opts.output.layout = C.AVF_LAYOUT_AUTO
	if o.Overwrite {
		opts.overwrite = 1
	}
	if o.Codec != "" {
		opts.codec = text(o.Codec)
	}
	if o.Container != "" {
		opts.container = text(o.Container)
	}
	if o.CompressionLevel != nil {
		opts.compression_level = C.int32_t(*o.CompressionLevel)
	}
	if n := len(o.CodecOptions); n > 0 {
		mem := C.malloc(C.size_t(n) * C.sizeof_AvfCodecOption)
		defer C.free(mem)
		opts.codec_options = (*C.AvfCodecOption)(mem)
		opts.codec_option_count = C.size_t(n)
		items := unsafe.Slice(opts.codec_options, n)
		i := 0
		for k, v := range o.CodecOptions {
			items[i] = C.AvfCodecOption{key: text(k), value: text(v)}
			i++
		}
	}
	if invalid {
		return nil, errors.New("embedded NUL")
	}
	var p *C.AvfEncoder
	if err := check(C.openEncoder(name, &opts, &p)); err != nil {
		return nil, err
	}
	return &Encoder{&handle[*C.AvfEncoder]{p: p, free: func(p *C.AvfEncoder) { C.avf_encoder_free(p) }}}, nil
}

func (e *Encoder) Write(a Audio) error {
	if err := e.enter(); err != nil {
		return err
	}
	defer e.mu.Unlock()
	_, err := process(a, Format{}, e.p, nil)
	return err
}

func (e *Encoder) Finish() error {
	if err := e.enter(); err != nil {
		return err
	}
	defer e.mu.Unlock()
	return check(C.finish(e.p))
}

func (e *Encoder) Bytes() ([]byte, error) {
	if err := e.enter(); err != nil {
		return nil, err
	}
	defer e.mu.Unlock()
	var n C.size_t
	p := C.avf_encoder_bytes(e.p, &n)
	if p == nil {
		return nil, errors.New("finish memory encoder first")
	}
	return copyBytes(p, n), nil
}

func SaveAudio(path string, a Audio, o EncodeOptions) error {
	e, err := OpenEncoder(path, o)
	if err != nil {
		return err
	}
	defer e.Close()
	if err = e.Write(a); err != nil {
		return err
	}
	return e.Finish()
}

type Converter struct{ *handle[*C.AvfConverter] }

func NewConverter(f Format) (*Converter, error) {
	var p *C.AvfConverter
	if err := check(C.converter(f.native(), &p)); err != nil {
		return nil, err
	}
	return &Converter{&handle[*C.AvfConverter]{p: p, free: func(p *C.AvfConverter) { C.avf_converter_free(p) }}}, nil
}

func process(a Audio, target Format, e *C.AvfEncoder, c *C.AvfConverter) (Audio, error) {
	if stride := a.stride(); stride == 0 || len(a.Data)%stride != 0 {
		return Audio{}, errors.New("invalid PCM frame size")
	}
	var b *C.AvfAudioBuffer
	err := check(C.process(e, c, a.Format.native(), C.int64_t(a.Frames()), bytesPtr(a.Data), C.size_t(len(a.Data)), target.native(), &b))
	if e != nil {
		return Audio{}, err
	}
	return audio(b, err)
}

func ConvertAudio(a Audio, f Format) (Audio, error) { return process(a, f, nil, nil) }

func (c *Converter) Process(a Audio) (Audio, error) {
	if err := c.enter(); err != nil {
		return Audio{}, err
	}
	defer c.mu.Unlock()
	return process(a, Format{}, nil, c.p)
}

func (c *Converter) Finish() (Audio, error) {
	if err := c.enter(); err != nil {
		return Audio{}, err
	}
	defer c.mu.Unlock()
	var b *C.AvfAudioBuffer
	err := check(C.flush(c.p, &b))
	return audio(b, err)
}

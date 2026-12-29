#ifndef AVIOFLOW_C_API_H
#define AVIOFLOW_C_API_H
#include <stddef.h>
#include <stdint.h>
#if defined(AVIOFLOW_STATIC)
#define AVF_API
#elif defined(_WIN32)
#ifdef AVIOFLOW_EXPORTS
#define AVF_API __declspec(dllexport)
#else
#define AVF_API __declspec(dllimport)
#endif
#else
#define AVF_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* Initialize options with the corresponding AVF_*_OPTIONS_INIT macro.
   Serialize access to each handle unless documented otherwise.
   Strings passed to functions are borrowed during the call. */
typedef int32_t AvfStatus;
enum {
  AVF_OK = 0,
  AVF_NEED_INPUT = 1,
  AVF_EOF = 2,
  AVF_ERROR_INVALID_ARGUMENT = -1,
  AVF_ERROR_INVALID_STATE = -2,
  AVF_ERROR_UNSUPPORTED = -3,
  AVF_ERROR_IO = -4,
  AVF_ERROR_DECODE = -5,
  AVF_ERROR_ENCODE = -6,
  AVF_ERROR_OUT_OF_MEMORY = -7,
  AVF_ERROR_INTERNAL = -8
};
typedef enum AvfSampleFormat {
  AVF_SAMPLE_FMT_AUTO = 0, /* preserve decoded type */
  AVF_SAMPLE_FMT_U8 = 1,
  AVF_SAMPLE_FMT_S16 = 2,
  AVF_SAMPLE_FMT_S32 = 3,
  AVF_SAMPLE_FMT_F32 = 4,
  AVF_SAMPLE_FMT_F64 = 5,
  AVF_SAMPLE_FMT_S64 = 6
} AvfSampleFormat;
typedef enum AvfSampleLayout {
  AVF_LAYOUT_PLANAR = 0,      /* planes[channel][sample] */
  AVF_LAYOUT_INTERLEAVED = 1, /* planes[0][sample * channels + channel] */
  AVF_LAYOUT_AUTO = 2
} AvfSampleLayout;
#define AVF_AUDIO_FORMAT_INIT                                                  \
  { AVF_SAMPLE_FMT_AUTO, AVF_LAYOUT_AUTO, 0, 0, 0 }
#define AVF_DECODE_OPTIONS_INIT                                                \
  { AVF_AUDIO_FORMAT_INIT, NULL, 0, 0, 0, 0 }
#define AVF_ENCODE_OPTIONS_INIT                                                \
  { NULL, NULL, 0, AVF_AUDIO_FORMAT_INIT, 0 }
#define AVF_TRACK_OPTIONS_INIT                                                 \
  { AVF_ENCODE_OPTIONS_INIT, 0, 0, AVF_REPLACE }
enum { AVF_REPLACE, AVF_APPEND };
enum { AVF_MAX_CHANNELS = 64 };

/* AUTO formats and zero rates/counts inherit source values in conversion
   requests. A zero mask in a concrete format means unspecified speaker
   positions. */
typedef struct AvfAudioFormat {
  int32_t dtype;  /* AvfSampleFormat, fixed ABI width */
  int32_t layout; /* AvfSampleLayout, fixed ABI width */
  int32_t sample_rate, channels;
  uint64_t channel_mask;
} AvfAudioFormat;
/* Native endian, tightly packed. frames counts samples per channel.
   Input memory is borrowed only for the duration of a synchronous call. */
typedef struct AvfAudioView {
  AvfAudioFormat format;
  int64_t frames;
  const uint8_t *planes[AVF_MAX_CHANNELS];
  size_t plane_bytes[AVF_MAX_CHANNELS];
} AvfAudioView;
typedef struct AvfAudioBuffer AvfAudioBuffer;
typedef struct AvfDecoder AvfDecoder;
typedef struct AvfEncoder AvfEncoder;
typedef struct AvfConverter AvfConverter;
typedef struct AvfMediaInfo AvfMediaInfo;
typedef struct AvfDecodeOptions {
  AvfAudioFormat output;
  const char *input_format;
  int32_t input_sample_rate, input_channels;
  int32_t stream_index,
      select_stream; /* select_stream=1 uses the absolute index */
} AvfDecodeOptions;
typedef struct AvfEncodeOptions {
  const char *codec;
  const char *container;
  int64_t bit_rate;
  AvfAudioFormat output;
  int32_t overwrite;
} AvfEncodeOptions;
/* Private encoder options. Strings are borrowed only during the call.
   -1 uses the codec default. libopus defaults to level 10 and VBR on. */
typedef struct AvfCodecOption {
  const char *key, *value;
} AvfCodecOption;
typedef struct AvfCodecOptions {
  int32_t compression_level;
  const AvfCodecOption *items;
  size_t count;
} AvfCodecOptions;
#define AVF_CODEC_OPTIONS_INIT                                                 \
  { -1, NULL, 0 }

typedef struct AvfTrackOptions {
  AvfEncodeOptions audio; /* null codec = stream copy */
  int32_t stream_index, select_stream, mode;
} AvfTrackOptions;
typedef struct AvfStreamInfo {
  int32_t index, is_default;
  const char *media_type, *codec, *language;
  int32_t sample_rate, channels;
  int64_t bit_rate;
  double duration;
} AvfStreamInfo;

/* Capture: one reader. stop may run concurrently and cancels a blocked read.
   Release the handle after the reader returns. */
typedef struct AvfCapture AvfCapture;
typedef enum AvfCaptureSource {
  AVF_CAPTURE_SYSTEM = 0,
  AVF_CAPTURE_MICROPHONE = 1
} AvfCaptureSource;

typedef struct AvfCaptureOptions {
  int32_t source;
  const char
      *device_id; /* Overrides source. NULL selects its default device. */
  AvfAudioFormat output;
  int32_t frame_ms, buffer_ms;
} AvfCaptureOptions;
#define AVF_CAPTURE_OPTIONS_INIT                                               \
  {                                                                            \
    AVF_CAPTURE_SYSTEM, NULL,                                                  \
        {AVF_SAMPLE_FMT_F32, AVF_LAYOUT_INTERLEAVED, 16000, 1, 0}, 20, 500     \
  }

typedef struct AvfCaptureInfo {
  int64_t timestamp_us; /* start of the last returned block, relative to capture
                           start */
  uint64_t dropped_frames; /* source sample frames lost to queue overflow */
  int32_t source_rate;
} AvfCaptureInfo;
/* Device strings are valid only during the callback. */
typedef void (*AvfCaptureVisitor)(int32_t source, const char *id,
                                  const char *name, void *user);
AVF_API AvfStatus avf_capture_devices(AvfCaptureVisitor, void *user);
AVF_API AvfStatus avf_capture_open(const AvfCaptureOptions *, AvfCapture **out);
/* One reader. Blocks until a full block is ready, an error occurs or stop
   returns the reader to AVF_EOF. Release each block with avf_audio_free(). */
AVF_API AvfStatus avf_capture_read(AvfCapture *, AvfAudioBuffer **out);
AVF_API AvfStatus avf_capture_info(const AvfCapture *, AvfCaptureInfo *out);
/* May run concurrently with read. Join the reader before freeing the handle. */
AVF_API AvfStatus avf_capture_stop(AvfCapture *);
AVF_API void avf_capture_free(AvfCapture *);

/* Thread-local, valid until the next status-returning call. */
AVF_API const char *avf_last_error(void);
/* Cumulative counters on the current thread. Copies count explicit PCM
   aggregation bytes, excluding codec-internal work and reallocations. */
typedef struct AvfAudioStats {
  uint64_t buffers_created, pcm_bytes_copied, conversion_calls;
} AvfAudioStats;
AVF_API AvfAudioStats avf_audio_stats(void);
AVF_API int32_t avf_last_native_error(void);
AVF_API void avf_set_log_level(int32_t level);
typedef void (*AvfVisitor)(const char *name, const char *description,
                           void *user);
enum { AVF_DECODERS, AVF_ENCODERS, AVF_DEMUXERS, AVF_MUXERS };
AVF_API AvfStatus avf_capabilities(int32_t kind, AvfVisitor visit, void *user);
AVF_API AvfStatus avf_devices(const char *backend, AvfVisitor visit,
                              void *user);

AVF_API AvfStatus avf_probe(const char *path, AvfMediaInfo **out);
AVF_API void avf_media_free(AvfMediaInfo *);
AVF_API const char *avf_media_container(const AvfMediaInfo *);
AVF_API double avf_media_duration(const AvfMediaInfo *);
AVF_API size_t avf_media_count(const AvfMediaInfo *);
/* Borrowed info and strings live as long as the owning media info. */
AVF_API const AvfStreamInfo *avf_media_stream(const AvfMediaInfo *,
                                              size_t index);

AVF_API const AvfAudioView *avf_audio_view(const AvfAudioBuffer *);
AVF_API void avf_audio_free(AvfAudioBuffer *);
AVF_API AvfStatus avf_decoder_open(const char *path, const AvfDecodeOptions *,
                                   AvfDecoder **out);
AVF_API AvfStatus avf_decoder_device(const char *backend, const char *name,
                                     const AvfDecodeOptions *,
                                     AvfDecoder **out);
/* If borrow != 0 keep the bytes unchanged until decoder destruction. */
AVF_API AvfStatus avf_decoder_memory(const uint8_t *, size_t size,
                                     int32_t borrow, const AvfDecodeOptions *,
                                     AvfDecoder **out);
AVF_API AvfStatus avf_decoder_stream(const AvfDecodeOptions *,
                                     AvfDecoder **out);
AVF_API AvfStatus avf_decoder_feed(AvfDecoder *, const uint8_t *, size_t size);
AVF_API AvfStatus avf_decoder_finish_input(AvfDecoder *);
AVF_API AvfStatus avf_decoder_info(AvfDecoder *, AvfMediaInfo **out);
/* Successful reads transfer ownership. NEED_INPUT and EOF set *out to NULL. */
AVF_API AvfStatus avf_decoder_read(AvfDecoder *, AvfAudioBuffer **out);
AVF_API AvfStatus avf_decoder_seek(AvfDecoder *, double seconds);
/* Consume from current position, up to the exclusive absolute stop in
   seconds (0 = through EOF). For seekable inputs only. */
AVF_API AvfStatus avf_decoder_read_all(AvfDecoder *, double stop,
                                       AvfAudioBuffer **out);
AVF_API void avf_decoder_free(AvfDecoder *);

AVF_API AvfStatus avf_converter_new(AvfAudioFormat output, AvfConverter **out);
AVF_API AvfStatus avf_converter_process(AvfConverter *, const AvfAudioView *,
                                        AvfAudioBuffer **out);
AVF_API AvfStatus avf_converter_finish(AvfConverter *, AvfAudioBuffer **out);
AVF_API void avf_converter_free(AvfConverter *);
AVF_API AvfStatus avf_convert_audio(const AvfAudioView *, AvfAudioFormat output,
                                    AvfAudioBuffer **out);

/* A NULL path selects in-memory encoding (default container wav).
   The first write determines the input format. */
AVF_API AvfStatus avf_encoder_open(const char *path, const AvfEncodeOptions *,
                                   AvfEncoder **out);
AVF_API AvfStatus avf_encoder_open_ex(const char *path,
                                      const AvfEncodeOptions *,
                                      const AvfCodecOptions *,
                                      AvfEncoder **out);
AVF_API AvfStatus avf_encoder_write(AvfEncoder *, const AvfAudioView *);
AVF_API AvfStatus avf_encoder_finish(AvfEncoder *);
/* Borrowed until encoder destruction, available after finish. */
AVF_API const uint8_t *avf_encoder_bytes(const AvfEncoder *, size_t *size);
AVF_API void avf_encoder_free(AvfEncoder *);
AVF_API AvfStatus avf_transcode_audio(const char *input, const char *output,
                                      const AvfEncodeOptions *);
AVF_API AvfStatus avf_transcode_audio_ex(const char *input, const char *output,
                                         const AvfEncodeOptions *,
                                         const AvfCodecOptions *);
AVF_API AvfStatus avf_extract_audio(const char *input, const char *output,
                                    const AvfTrackOptions *);
AVF_API AvfStatus avf_extract_audio_ex(const char *input, const char *output,
                                       const AvfTrackOptions *,
                                       const AvfCodecOptions *);
AVF_API AvfStatus avf_mux_audio(const char *video, const char *audio,
                                const char *output, const AvfTrackOptions *);
AVF_API AvfStatus avf_mux_audio_ex(const char *video, const char *audio,
                                   const char *output, const AvfTrackOptions *,
                                   const AvfCodecOptions *);
#ifdef __cplusplus
}
#endif
#endif

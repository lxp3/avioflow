#include "audio/decoder.h"
#include "audio/encoder.h"
#include "capture/capture.h"
#include <cstdio>
extern "C" {
#include <libavdevice/avdevice.h>
}
using namespace avf;
namespace {
thread_local char message[1024]{};
thread_local int native = 0;
template <class F> int guard(F fn) noexcept {
  message[0] = 0;
  native = 0;
  try {
    return fn();
  } catch (const Error &e) {
    std::snprintf(message, sizeof(message), "%s", e.what());
    native = e.native;
    return e.status;
  } catch (const std::bad_alloc &) {
    std::strcpy(message, "out of memory");
    return AVF_ERROR_OUT_OF_MEMORY;
  } catch (const std::exception &e) {
    std::snprintf(message, sizeof(message), "%s", e.what());
  } catch (...) {
    std::strcpy(message, "unexpected native error");
  }
  return AVF_ERROR_INTERNAL;
}
template <class T> T &ref(T *p) {
  require(p, "null argument");
  return *p;
}
template <class T, class F> int create(T **out, F fn) {
  return guard([&]() {
    ref(out) = nullptr;
    *out = fn().release();
    return AVF_OK;
  });
}
AvfDecodeOptions decode_options(const AvfDecodeOptions *o) {
  return o ? *o : AvfDecodeOptions AVF_DECODE_OPTIONS_INIT;
}
AvfEncodeOptions encode_options(const AvfEncodeOptions *o) {
  return o ? *o : AvfEncodeOptions AVF_ENCODE_OPTIONS_INIT;
}
AvfTrackOptions track_options(const AvfTrackOptions *o) {
  return o ? *o : AvfTrackOptions AVF_TRACK_OPTIONS_INIT;
}
void devices_init() {
  static const bool initialized = []() {
    avdevice_register_all();
    return true;
  }();
  (void)initialized;
}
} // namespace
AvfAudioStats avf_audio_stats() { return stats; }
const char *avf_last_error() { return message; }
int32_t avf_last_native_error() { return native; }
void avf_set_log_level(int32_t level) { av_log_set_level(level); }
AvfStatus avf_capabilities(int32_t kind, AvfVisitor visit, void *user) {
  return guard([&] {
    require(visit && kind >= AVF_DECODERS && kind <= AVF_MUXERS,
            "invalid capabilities query");
    void *it = nullptr;
    if (kind == AVF_DEMUXERS) {
      while (auto *f = av_demuxer_iterate(&it))
        visit(f->name, f->long_name, user);
    } else if (kind == AVF_MUXERS) {
      while (auto *f = av_muxer_iterate(&it))
        visit(f->name, f->long_name, user);
    } else
      while (auto *c = av_codec_iterate(&it)) {
        if (c->type == AVMEDIA_TYPE_AUDIO &&
            (kind == AVF_ENCODERS ? av_codec_is_encoder(c)
                                  : av_codec_is_decoder(c)))
          visit(c->name, c->long_name, user);
      }
    return AVF_OK;
  });
}
AvfStatus avf_devices(const char *backend, AvfVisitor visit, void *user) {
  return guard([&] {
    devices_init();
    require(backend && visit, "backend and visitor required");
    auto *f = av_find_input_format(backend);
    require(f, "unknown device backend", AVF_ERROR_UNSUPPORTED);
    AVDeviceInfoList *raw = nullptr;
    int err = avdevice_list_input_sources(f, nullptr, nullptr, &raw);
    std::unique_ptr<AVDeviceInfoList, Deleter<avdevice_free_list_devices>> list(
        raw);
    check(err, "list input devices");
    for (int i = 0; list && i < list->nb_devices; i++) {
      auto *d = list->devices[i];
      visit(d->device_name, d->device_description, user);
    }
    return AVF_OK;
  });
}
AvfStatus avf_probe(const char *path, AvfMediaInfo **out) {
  return create(
      out, [&] { return std::make_unique<AvfMediaInfo>(*open_input(path)); });
}
void avf_media_free(AvfMediaInfo *p) { delete p; }
const char *avf_media_container(const AvfMediaInfo *p) {
  return p ? p->container.c_str() : nullptr;
}
double avf_media_duration(const AvfMediaInfo *p) { return p ? p->duration : 0; }
size_t avf_media_count(const AvfMediaInfo *p) {
  return p ? p->streams.size() : 0;
}
const AvfStreamInfo *avf_media_stream(const AvfMediaInfo *p, size_t i) {
  return p && i < p->streams.size() ? &p->streams[i] : nullptr;
}
const AvfAudioView *avf_audio_view(const AvfAudioBuffer *p) {
  return p ? &p->view : nullptr;
}
void avf_audio_free(AvfAudioBuffer *p) { delete p; }
AvfStatus avf_decoder_open(const char *path, const AvfDecodeOptions *o,
                           AvfDecoder **out) {
  return create(out, [&] {
    require(path, "path required");
    auto p = std::make_unique<AvfDecoder>(decode_options(o));
    p->open(path);
    return p;
  });
}
AvfStatus avf_decoder_device(const char *backend, const char *name,
                             const AvfDecodeOptions *o, AvfDecoder **out) {
  return create(out, [&] {
    devices_init();
    require(backend && name, "backend and device required");
    auto p = std::make_unique<AvfDecoder>(decode_options(o));
    p->open(name, backend);
    return p;
  });
}
AvfStatus avf_decoder_memory(const uint8_t *src, size_t n, int32_t borrow,
                             const AvfDecodeOptions *o, AvfDecoder **out) {
  return create(out, [&] {
    require(src && n && n <= PTRDIFF_MAX, "invalid input bytes");
    auto p = std::make_unique<AvfDecoder>(decode_options(o));
    if (borrow)
      p->bytes.borrowed = src;
    else
      p->bytes.bytes.assign(src, src + n);
    p->bytes.length = n;
    p->open(nullptr);
    return p;
  });
}
AvfStatus avf_decoder_stream(const AvfDecodeOptions *o, AvfDecoder **out) {
  return create(out, [&] {
    auto p = std::make_unique<AvfDecoder>(decode_options(o));
    p->stream();
    return p;
  });
}
AvfStatus avf_decoder_feed(AvfDecoder *p, const uint8_t *data, size_t n) {
  return guard([&] {
    ref(p).bytes.feed(data, n);
    return AVF_OK;
  });
}
AvfStatus avf_decoder_finish_input(AvfDecoder *p) {
  return guard([&] {
    require(ref(p).bytes.push, "not a push decoder", AVF_ERROR_INVALID_STATE);
    p->bytes.closed = true;
    return AVF_OK;
  });
}
AvfStatus avf_decoder_info(AvfDecoder *p, AvfMediaInfo **out) {
  return create(out, [&] {
    require(bool(ref(p).input), "no container", AVF_ERROR_INVALID_STATE);
    return std::make_unique<AvfMediaInfo>(*p->input);
  });
}
AvfStatus avf_decoder_read(AvfDecoder *p, AvfAudioBuffer **out) {
  return guard([&] {
    ref(out) = nullptr;
    Buffer b;
    int status = ref(p).read(b);
    *out = b.release();
    return status;
  });
}
AvfStatus avf_decoder_seek(AvfDecoder *p, double seconds) {
  return guard([&] {
    ref(p).seek(seconds);
    return AVF_OK;
  });
}
AvfStatus avf_decoder_read_all(AvfDecoder *p, double stop,
                               AvfAudioBuffer **out) {
  return create(out, [&] { return ref(p).read_all(stop); });
}
void avf_decoder_free(AvfDecoder *p) { delete p; }
AvfStatus avf_converter_new(AvfAudioFormat target, AvfConverter **out) {
  return create(out, [&] { return std::make_unique<AvfConverter>(target); });
}
AvfStatus avf_converter_process(AvfConverter *p, const AvfAudioView *v,
                                AvfAudioBuffer **out) {
  return create(out, [&] { return ref(p).process(ref(v)); });
}
AvfStatus avf_converter_finish(AvfConverter *p, AvfAudioBuffer **out) {
  return guard([&] {
    ref(out) = nullptr;
    *out = ref(p).finish().release();
    return *out ? AVF_OK : AVF_EOF;
  });
}
void avf_converter_free(AvfConverter *p) { delete p; }
AvfStatus avf_convert_audio(const AvfAudioView *v, AvfAudioFormat target,
                            AvfAudioBuffer **out) {
  return create(out, [&] {
    AvfConverter c(target);
    validate(ref(v));
    if (same(resolve(v->format, target), v->format))
      return copy(*v);
    auto result = std::make_unique<AvfAudioBuffer>();
    for (int64_t offset = 0; offset < v->frames;) {
      auto part =
          slice(*v, offset, std::min<int64_t>(v->frames - offset, 65536));
      result->append(c.process(part)->view);
      offset += part.frames;
    }
    if (!v->frames)
      return c.process(*v);
    while (auto tail = c.finish())
      result->append(tail->view);
    return result;
  });
}
AvfStatus avf_encoder_open(const char *path, const AvfEncodeOptions *o,
                           AvfEncoder **out) {
  return avf_encoder_open_ex(path, o, nullptr, out);
}
AvfStatus avf_encoder_open_ex(const char *path, const AvfEncodeOptions *o,
                              const AvfCodecOptions *params, AvfEncoder **out) {
  return create(out, [&] {
    return std::make_unique<AvfEncoder>(path, encode_options(o), params);
  });
}
AvfStatus avf_encoder_write(AvfEncoder *p, const AvfAudioView *v) {
  return guard([&] {
    ref(p).write(ref(v));
    return AVF_OK;
  });
}
AvfStatus avf_encoder_finish(AvfEncoder *p) {
  return guard([&] {
    ref(p).finish();
    return AVF_OK;
  });
}
const uint8_t *avf_encoder_bytes(const AvfEncoder *p, size_t *n) {
  if (n)
    *n = p && p->finished ? p->mux.size : 0;
  return p && p->finished ? p->mux.data : nullptr;
}
void avf_encoder_free(AvfEncoder *p) { delete p; }
AvfStatus avf_transcode_audio(const char *in, const char *out,
                              const AvfEncodeOptions *o) {
  return avf_transcode_audio_ex(in, out, o, nullptr);
}
AvfStatus avf_transcode_audio_ex(const char *in, const char *out,
                                 const AvfEncodeOptions *o,
                                 const AvfCodecOptions *params) {
  return guard([&] {
    auto opts = track_options(nullptr);
    opts.audio = encode_options(o);
    tracks(nullptr, in, out, opts, params, true);
    return AVF_OK;
  });
}
AvfStatus avf_extract_audio(const char *in, const char *out,
                            const AvfTrackOptions *o) {
  return avf_extract_audio_ex(in, out, o, nullptr);
}
AvfStatus avf_extract_audio_ex(const char *in, const char *out,
                               const AvfTrackOptions *o,
                               const AvfCodecOptions *params) {
  return guard([&] {
    tracks(nullptr, in, out, track_options(o), params);
    return AVF_OK;
  });
}
AvfStatus avf_mux_audio(const char *video, const char *audio, const char *out,
                        const AvfTrackOptions *o) {
  return avf_mux_audio_ex(video, audio, out, o, nullptr);
}
AvfStatus avf_mux_audio_ex(const char *video, const char *audio,
                           const char *out, const AvfTrackOptions *o,
                           const AvfCodecOptions *params) {
  return guard([&] {
    require(video, "video required");
    tracks(video, audio, out, track_options(o), params);
    return AVF_OK;
  });
}
AvfStatus avf_capture_devices(AvfCaptureVisitor visit, void *user) {
  return guard([&] {
    require(visit, "visitor required");
    capture_devices(visit, user);
    return AVF_OK;
  });
}
AvfStatus avf_capture_open(const AvfCaptureOptions *o, AvfCapture **out) {
  return create(out, [&] {
    return std::make_unique<AvfCapture>(
        o ? *o : AvfCaptureOptions AVF_CAPTURE_OPTIONS_INIT);
  });
}
AvfStatus avf_capture_read(AvfCapture *p, AvfAudioBuffer **out) {
  return guard([&] {
    ref(out) = nullptr;
    *out = ref(p).read().release();
    return *out ? AVF_OK : AVF_EOF;
  });
}
AvfStatus avf_capture_info(const AvfCapture *p, AvfCaptureInfo *out) {
  return guard([&] {
    ref(out) = ref(p).info();
    return AVF_OK;
  });
}
AvfStatus avf_capture_stop(AvfCapture *p) {
  return guard([&] {
    ref(p).stop();
    return AVF_OK;
  });
}
void avf_capture_free(AvfCapture *p) { delete p; }

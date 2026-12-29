#pragma once
#include "c_api.h"
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace avioflow {
using AudioView = AvfAudioView;
namespace detail {
template <class T> constexpr int dtype();
}
struct AudioFormat : AvfAudioFormat {
  constexpr AudioFormat(int type = AVF_SAMPLE_FMT_AUTO,
                        int packing = AVF_LAYOUT_AUTO, int rate = 0,
                        int count = 0, uint64_t mask = 0)
      : AvfAudioFormat{type, packing, rate, count, mask} {}
  template <class T>
  static constexpr AudioFormat interleaved(int rate = 0, int channels = 0) {
    static_assert(detail::dtype<T>() != AVF_SAMPLE_FMT_AUTO,
                  "unsupported sample type");
    return {detail::dtype<T>(), AVF_LAYOUT_INTERLEAVED, rate, channels};
  }
  template <class T>
  static constexpr AudioFormat planar(int rate = 0, int channels = 0) {
    static_assert(detail::dtype<T>() != AVF_SAMPLE_FMT_AUTO,
                  "unsupported sample type");
    return {detail::dtype<T>(), AVF_LAYOUT_PLANAR, rate, channels};
  }
};
struct DecodeOptions {
  AudioFormat output;
  std::string input_format;
  int input_sample_rate = 0, input_channels = 0;
  std::optional<int> stream_index;
  DecodeOptions() = default;
  DecodeOptions(AudioFormat format) : output(format) {}
};
struct EncodeOptions {
  std::string codec, container;
  int64_t bit_rate = 0;
  AudioFormat output;
  bool overwrite = false;
  std::optional<int> compression_level;
  std::map<std::string, std::string> codec_options;
};
struct TrackOptions : EncodeOptions {
  std::optional<int> stream_index;
};
class Error : public std::runtime_error {
public:
  int status, native;
  explicit Error(int code)
      : runtime_error(avf_last_error()), status(code),
        native(avf_last_native_error()) {}
};
namespace detail {
inline const char *optional_text(const std::string &s) {
  return s.empty() ? nullptr : s.c_str();
}
inline AvfDecodeOptions native(const DecodeOptions &o) {
  return {o.output,
          optional_text(o.input_format),
          o.input_sample_rate,
          o.input_channels,
          o.stream_index.value_or(0),
          o.stream_index.has_value()};
}
struct CodecParams {
  std::vector<AvfCodecOption> items;
  AvfCodecOptions config = AVF_CODEC_OPTIONS_INIT;
  explicit CodecParams(const EncodeOptions &o) {
    if (o.compression_level && *o.compression_level < 0)
      throw std::invalid_argument("negative compression_level");
    items.reserve(o.codec_options.size());
    for (const auto &[key, value] : o.codec_options) {
      if (key.find('\0') != std::string::npos ||
          value.find('\0') != std::string::npos)
        throw std::invalid_argument("embedded null in codec option");
      items.push_back({key.c_str(), value.c_str()});
    }
    config = {o.compression_level.value_or(-1), items.data(), items.size()};
  }
};
inline AvfEncodeOptions native(const EncodeOptions &o) {
  return {optional_text(o.codec), optional_text(o.container), o.bit_rate,
          o.output, o.overwrite};
}
inline AvfTrackOptions native(const TrackOptions &o, int mode) {
  return {native(static_cast<const EncodeOptions &>(o)),
          o.stream_index.value_or(0), o.stream_index.has_value(), mode};
}
inline void check(int code) {
  if (code < 0)
    throw Error(code);
  if (code == AVF_NEED_INPUT)
    throw std::logic_error("use try_read() for nonblocking inputs");
}
template <class T, void (*Free)(T *)> struct Release {
  void operator()(T *p) const noexcept { Free(p); }
};
template <class T, void (*Free)(T *)>
using Handle = std::unique_ptr<T, Release<T, Free>>;
template <class T> constexpr int dtype() {
  if constexpr (std::is_same_v<T, uint8_t>)
    return AVF_SAMPLE_FMT_U8;
  if constexpr (std::is_same_v<T, int16_t>)
    return AVF_SAMPLE_FMT_S16;
  if constexpr (std::is_same_v<T, int32_t>)
    return AVF_SAMPLE_FMT_S32;
  if constexpr (std::is_same_v<T, int64_t>)
    return AVF_SAMPLE_FMT_S64;
  if constexpr (std::is_same_v<T, float>)
    return AVF_SAMPLE_FMT_F32;
  if constexpr (std::is_same_v<T, double>)
    return AVF_SAMPLE_FMT_F64;
  return AVF_SAMPLE_FMT_AUTO;
}
} // namespace detail
// A non-owning view over contiguous interleaved PCM. Count includes all
// channels.
template <class T>
inline AudioView interleaved_view(const T *samples, size_t count,
                                  int sample_rate, int channels) {
  if (channels <= 0 || channels > AVF_MAX_CHANNELS || sample_rate <= 0 ||
      count % channels || (count && !samples) ||
      count > PTRDIFF_MAX / sizeof(T))
    throw std::invalid_argument("invalid PCM span");
  AudioView result{};
  result.format = AudioFormat::interleaved<T>(sample_rate, channels);
  result.frames = count / channels;
  result.planes[0] = reinterpret_cast<const uint8_t *>(samples);
  result.plane_bytes[0] = count * sizeof(T);
  return result;
}
class AudioBuffer {
  detail::Handle<AvfAudioBuffer, avf_audio_free> handle;

public:
  explicit AudioBuffer(AvfAudioBuffer *owned = nullptr) : handle(owned) {}
  explicit operator bool() const { return bool(handle); }
  const AudioView &view() const & {
    if (!handle)
      throw std::logic_error("empty buffer");
    return *avf_audio_view(handle.get());
  }
  const AudioView &view() const && = delete;
  operator const AudioView &() const & { return view(); }
  operator const AudioView &() const && = delete;
  int sample_rate() const { return format().sample_rate; }
  int channels() const { return format().channels; }
  AvfAudioFormat format() const { return view().format; }
  int64_t frames() const { return view().frames; }
  size_t size_bytes() const {
    return view().plane_bytes[0] *
           (format().layout == AVF_LAYOUT_PLANAR ? format().channels : 1);
  }
  template <class T> const T *data(int plane = 0) const & {
    static_assert(detail::dtype<T>() != AVF_SAMPLE_FMT_AUTO,
                  "unsupported sample type");
    auto f = format();
    if (f.dtype != detail::dtype<T>())
      throw std::invalid_argument("sample type mismatch");
    if (plane < 0 || plane >= (f.layout == AVF_LAYOUT_PLANAR ? f.channels : 1))
      throw std::out_of_range("plane");
    auto *p = view().planes[plane];
    if (reinterpret_cast<uintptr_t>(p) % alignof(T))
      throw std::runtime_error("unaligned plane");
    return reinterpret_cast<const T *>(p);
  }
  template <class T> const T *data(int = 0) const && = delete;
};
struct NamedItem {
  std::string name, description;
};
namespace detail {
struct Collection {
  std::vector<NamedItem> items;
  std::exception_ptr failure;
  static void add(const char *name, const char *description,
                  void *user) noexcept {
    auto &self = *static_cast<Collection *>(user);
    if (self.failure)
      return;
    try {
      self.items.push_back({name ? name : "", description ? description : ""});
    } catch (...) {
      self.failure = std::current_exception();
    }
  }
  std::vector<NamedItem> take() {
    if (failure)
      std::rethrow_exception(failure);
    return std::move(items);
  }
};
} // namespace detail
inline std::vector<NamedItem> capabilities(int kind) {
  detail::Collection result;
  detail::check(avf_capabilities(kind, detail::Collection::add, &result));
  return result.take();
}
inline std::vector<NamedItem> devices(const std::string &backend) {
  detail::Collection result;
  detail::check(avf_devices(backend.c_str(), detail::Collection::add, &result));
  return result.take();
}
struct CaptureDevice {
  std::string id, name;
  AvfCaptureSource source;
};
struct CaptureOptions {
  AudioFormat output = AudioFormat::interleaved<float>(16000, 1);
  int frame_ms = 20, buffer_ms = 500;
  CaptureOptions() = default;
  CaptureOptions(AudioFormat format) : output(format) {}
};

class AudioCapture {
  detail::Handle<AvfCapture, avf_capture_free> handle;
  AudioCapture(int source, const char *id, const CaptureOptions &options) {
    AvfCaptureOptions o{source, id, options.output, options.frame_ms,
                        options.buffer_ms};
    AvfCapture *p = nullptr;
    detail::check(avf_capture_open(&o, &p));
    handle.reset(p);
  }

public:
  static AudioCapture system(const CaptureOptions &options = {}) {
    return AudioCapture(AVF_CAPTURE_SYSTEM, nullptr, options);
  }
  static AudioCapture microphone(const CaptureOptions &options = {}) {
    return AudioCapture(AVF_CAPTURE_MICROPHONE, nullptr, options);
  }
  static AudioCapture device(const std::string &id,
                             const CaptureOptions &options = {}) {
    if (id.empty())
      throw std::invalid_argument("empty capture device id");
    return AudioCapture(AVF_CAPTURE_SYSTEM, id.c_str(), options);
  }
  static std::vector<CaptureDevice> devices() {
    struct List {
      std::vector<CaptureDevice> items;
      std::exception_ptr failure;
    } result;
    detail::check(avf_capture_devices(
        [](int32_t source, const char *id, const char *name,
           void *user) noexcept {
          auto &list = *static_cast<List *>(user);
          if (list.failure)
            return;
          try {
            list.items.push_back(
                {id, name, static_cast<AvfCaptureSource>(source)});
          } catch (...) {
            list.failure = std::current_exception();
          }
        },
        &result));
    if (result.failure)
      std::rethrow_exception(result.failure);
    return std::move(result.items);
  }
  AudioBuffer read() {
    AvfAudioBuffer *p = nullptr;
    detail::check(avf_capture_read(handle.get(), &p));
    return AudioBuffer(p);
  }
  AvfCaptureInfo info() const {
    AvfCaptureInfo result{};
    detail::check(avf_capture_info(handle.get(), &result));
    return result;
  }
  void stop() { detail::check(avf_capture_stop(handle.get())); }
};

class MediaInfo {
  detail::Handle<AvfMediaInfo, avf_media_free> handle;

public:
  explicit MediaInfo(AvfMediaInfo *owned) : handle(owned) {}
  std::string container() const { return avf_media_container(handle.get()); }
  double duration() const { return avf_media_duration(handle.get()); }
  size_t size() const { return avf_media_count(handle.get()); }
  const AvfStreamInfo &stream(size_t i) const & {
    auto *s = avf_media_stream(handle.get(), i);
    if (!s)
      throw std::out_of_range("stream");
    return *s;
  }
  const AvfStreamInfo &stream(size_t) const && = delete;
};
inline MediaInfo probe(const std::string &path) {
  AvfMediaInfo *p = nullptr;
  detail::check(avf_probe(path.c_str(), &p));
  return MediaInfo(p);
}
enum class ReadStatus {
  Frame = AVF_OK,
  NeedInput = AVF_NEED_INPUT,
  End = AVF_EOF
};
struct ReadResult {
  ReadStatus status;
  AudioBuffer buffer;
};
class AudioDecoder {
  detail::Handle<AvfDecoder, avf_decoder_free> handle;
  explicit AudioDecoder(AvfDecoder *p) : handle(p) {}

public:
  explicit AudioDecoder(const std::string &path,
                        const DecodeOptions &opts = {}) {
    auto native = detail::native(opts);
    AvfDecoder *p = nullptr;
    detail::check(avf_decoder_open(path.c_str(), &native, &p));
    handle.reset(p);
  }
  static AudioDecoder memory(const uint8_t *bytes, size_t size,
                             const DecodeOptions &opts = {},
                             bool borrow = false) {
    auto native = detail::native(opts);
    AvfDecoder *p = nullptr;
    detail::check(avf_decoder_memory(bytes, size, borrow, &native, &p));
    return AudioDecoder(p);
  }
  static AudioDecoder device(const std::string &backend,
                             const std::string &name,
                             const DecodeOptions &opts = {}) {
    auto native = detail::native(opts);
    AvfDecoder *p = nullptr;
    detail::check(
        avf_decoder_device(backend.c_str(), name.c_str(), &native, &p));
    return AudioDecoder(p);
  }
  static AudioDecoder stream(const DecodeOptions &opts) {
    auto native = detail::native(opts);
    AvfDecoder *p = nullptr;
    detail::check(avf_decoder_stream(&native, &p));
    return AudioDecoder(p);
  }
  void feed(const uint8_t *data, size_t n) {
    detail::check(avf_decoder_feed(handle.get(), data, n));
  }
  void finish_input() { detail::check(avf_decoder_finish_input(handle.get())); }
  MediaInfo info() const {
    AvfMediaInfo *p = nullptr;
    detail::check(avf_decoder_info(handle.get(), &p));
    return MediaInfo(p);
  }
  void seek(double seconds) {
    detail::check(avf_decoder_seek(handle.get(), seconds));
  }
  ReadResult try_read() {
    AvfAudioBuffer *p = nullptr;
    int status = avf_decoder_read(handle.get(), &p);
    if (status < 0)
      throw Error(status);
    return {static_cast<ReadStatus>(status), AudioBuffer(p)};
  }
  AudioBuffer read() {
    auto result = try_read();
    detail::check(static_cast<int>(result.status));
    return std::move(result.buffer);
  }
  AudioBuffer read_all(double stop = 0) {
    AvfAudioBuffer *p = nullptr;
    detail::check(avf_decoder_read_all(handle.get(), stop, &p));
    return AudioBuffer(p);
  }
};
class AudioConverter {
  detail::Handle<AvfConverter, avf_converter_free> handle;

public:
  explicit AudioConverter(AvfAudioFormat format) {
    AvfConverter *p = nullptr;
    detail::check(avf_converter_new(format, &p));
    handle.reset(p);
  }
  AudioBuffer process(const AudioView &input) {
    AvfAudioBuffer *p = nullptr;
    detail::check(avf_converter_process(handle.get(), &input, &p));
    return AudioBuffer(p);
  }
  AudioBuffer finish() {
    AvfAudioBuffer *p = nullptr;
    detail::check(avf_converter_finish(handle.get(), &p));
    return AudioBuffer(p);
  }
};
class AudioEncoder {
  detail::Handle<AvfEncoder, avf_encoder_free> handle;
  static AvfEncoder *open(const char *path, const EncodeOptions &opts) {
    auto native = detail::native(opts);
    detail::CodecParams params(opts);
    AvfEncoder *p = nullptr;
    detail::check(avf_encoder_open_ex(path, &native, &params.config, &p));
    return p;
  }
  explicit AudioEncoder(AvfEncoder *p) : handle(p) {}

public:
  explicit AudioEncoder(const std::string &path, const EncodeOptions &opts = {})
      : handle(open(path.c_str(), opts)) {}
  static AudioEncoder memory(const EncodeOptions &opts = {}) {
    return AudioEncoder(open(nullptr, opts));
  }
  void write(const AudioView &v) {
    detail::check(avf_encoder_write(handle.get(), &v));
  }
  void finish() { detail::check(avf_encoder_finish(handle.get())); }
  std::vector<uint8_t> bytes() const {
    size_t n = 0;
    auto p = avf_encoder_bytes(handle.get(), &n);
    if (!p)
      throw std::logic_error("finish memory encoder first");
    return {p, p + n};
  }
};
inline AudioBuffer load_audio(const std::string &path,
                              const DecodeOptions &opts = {}, double start = 0,
                              double stop = 0) {
  AudioDecoder d(path, opts);
  if (start)
    d.seek(start);
  return d.read_all(stop);
}
// A typed load produces interleaved samples. Omit T to retain the native
// layout.
template <class T>
inline AudioBuffer load_audio(const std::string &path, int sample_rate = 0,
                              int channels = 0) {
  return load_audio(path, AudioFormat::interleaved<T>(sample_rate, channels));
}
inline AudioBuffer convert_audio(const AudioView &v, AvfAudioFormat target) {
  AvfAudioBuffer *p = nullptr;
  detail::check(avf_convert_audio(&v, target, &p));
  return AudioBuffer(p);
}
inline void save_audio(const std::string &path, const AudioView &v,
                       const EncodeOptions &opts = {}) {
  AudioEncoder e(path, opts);
  e.write(v);
  e.finish();
}
inline void transcode_audio(const std::string &in, const std::string &out,
                            const EncodeOptions &opts = {}) {
  auto native = detail::native(opts);
  detail::CodecParams params(opts);
  detail::check(
      avf_transcode_audio_ex(in.c_str(), out.c_str(), &native, &params.config));
}
inline void extract_audio(const std::string &input, const std::string &output,
                          const TrackOptions &options = {}) {
  auto native = detail::native(options, AVF_REPLACE);
  detail::CodecParams params(options);
  detail::check(avf_extract_audio_ex(input.c_str(), output.c_str(), &native,
                                     &params.config));
}
inline void replace_audio(const std::string &video, const std::string &audio,
                          const std::string &output,
                          const TrackOptions &options = {}) {
  auto native = detail::native(options, AVF_REPLACE);
  detail::CodecParams params(options);
  detail::check(avf_mux_audio_ex(video.c_str(), audio.c_str(), output.c_str(),
                                 &native, &params.config));
}
inline void append_audio(const std::string &video, const std::string &audio,
                         const std::string &output,
                         const TrackOptions &options = {}) {
  auto native = detail::native(options, AVF_APPEND);
  detail::CodecParams params(options);
  detail::check(avf_mux_audio_ex(video.c_str(), audio.c_str(), output.c_str(),
                                 &native, &params.config));
}
} // namespace avioflow

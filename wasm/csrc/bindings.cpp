#include <avioflow/avioflow.hpp>
#include <emscripten/bind.h>
#include <emscripten/heap.h>

using namespace avioflow;
using emscripten::typed_memory_view;
using emscripten::val;
namespace {
template <class T> T get(const val &o, const char *key, T fallback = {}) {
  auto v = o[key];
  return v.isUndefined() || v.isNull() ? fallback : v.as<T>();
}
AudioFormat format(const val &o) {
  return {get<int>(o, "type"), AVF_LAYOUT_INTERLEAVED,
          get<int>(o, "sampleRate"), get<int>(o, "channels")};
}
DecodeOptions decode(const val &o) {
  DecodeOptions opts(format(o));
  opts.input_format = get<std::string>(o, "inputFormat");
  opts.input_sample_rate = get<int>(o, "inputSampleRate");
  opts.input_channels = get<int>(o, "inputChannels");
  if (!o["streamIndex"].isUndefined())
    opts.stream_index = o["streamIndex"].as<int>();
  return opts;
}
TrackOptions encode(const val &o) {
  TrackOptions opts;
  opts.codec = get<std::string>(o, "codec");
  opts.container = get<std::string>(o, "container");
  opts.output = format(o);
  opts.output.layout = AVF_LAYOUT_AUTO;
  opts.overwrite = get<bool>(o, "overwrite");
  opts.bit_rate = get<int>(o, "bitRate");
  if (!o["compressionLevel"].isUndefined())
    opts.compression_level = o["compressionLevel"].as<int>();
  auto options = o["codecOptions"];
  if (!options.isUndefined()) {
    auto keys = val::global("Object").call<val>("keys", options);
    auto count = keys["length"].as<unsigned>();
    for (unsigned i = 0; i < count; ++i) {
      auto key = keys[i].as<std::string>();
      opts.codec_options.emplace(key, options[key].as<std::string>());
    }
  }
  if (!o["streamIndex"].isUndefined())
    opts.stream_index = o["streamIndex"].as<int>();
  return opts;
}
val stream_info(const MediaInfo &info) {
  auto r = val::object(), streams = val::array();
  r.set("container", info.container());
  r.set("duration", info.duration());
  for (size_t i = 0; i < info.size(); ++i) {
    auto &s = info.stream(i);
    auto v = val::object();
    v.set("index", s.index);
    v.set("isDefault", bool(s.is_default));
    v.set("mediaType", std::string(s.media_type ? s.media_type : ""));
    v.set("codec", std::string(s.codec ? s.codec : ""));
    v.set("language", std::string(s.language ? s.language : ""));
    v.set("sampleRate", s.sample_rate);
    v.set("channels", s.channels);
    v.set("duration", s.duration);
    v.set("bitRate", double(s.bit_rate));
    streams.call<void>("push", v);
  }
  r.set("streams", streams);
  return r;
}
val copy_out(const uint8_t *data, size_t n) {
  return val(typed_memory_view(n, data)).call<val>("slice");
}
val block(AudioBuffer b) {
  if (!b)
    return val::null();
  auto v = val::object();
  v.set("data", copy_out(b.view().planes[0], b.size_bytes()));
  v.set("type", b.format().dtype);
  v.set("channels", b.channels());
  v.set("sampleRate", b.sample_rate());
  v.set("frames", double(b.frames()));
  return v;
}
std::vector<uint8_t> copy_in(const val &bytes) {
  std::vector<uint8_t> v(bytes["byteLength"].as<size_t>());
  val(typed_memory_view(v.size(), v.data())).call<void>("set", bytes);
  return v;
}
struct Input {
  std::vector<uint8_t> bytes;
  AudioView view{};
  explicit Input(const val &o) : bytes(copy_in(o["data"])) {
    auto f = format(o);
    constexpr int widths[] = {0, 1, 2, 4, 4, 8, 8};
    if (f.dtype < 1 || f.dtype > AVF_SAMPLE_FMT_S64 || f.channels <= 0 ||
        f.channels > AVF_MAX_CHANNELS)
      throw std::invalid_argument("invalid PCM format");
    auto stride = widths[f.dtype] * f.channels;
    if (bytes.size() % stride)
      throw std::invalid_argument("incomplete PCM frame");
    view.format = f;
    view.frames = bytes.size() / stride;
    view.planes[0] = bytes.data();
    view.plane_bytes[0] = bytes.size();
  }
};
struct Decoder {
  std::vector<uint8_t> storage;
  AudioDecoder d;
  AudioDecoder open(const val &src, const DecodeOptions &o) {
    if (src.isNull())
      return AudioDecoder::stream(o);
    if (src.typeOf().as<std::string>() == "string")
      return AudioDecoder(src.as<std::string>(), o);
    storage = copy_in(src);
    return AudioDecoder::memory(storage.data(), storage.size(), o, true);
  }
  Decoder(val src, val o) : d(open(src, decode(o))) {}
  void feed(val data) {
    auto b = copy_in(data);
    d.feed(b.data(), b.size());
  }
  void finish_input() { d.finish_input(); }
  void seek(double start) { d.seek(start); }
  val read() {
    auto r = d.try_read();
    return r.status == ReadStatus::NeedInput ? val::undefined()
                                             : block(std::move(r.buffer));
  }
  val all(double stop) { return block(d.read_all(stop)); }
  val info() { return stream_info(d.info()); }
};
struct Encoder {
  AudioEncoder e;
  Encoder(val path, val opts)
      : e(path.isNull() ? AudioEncoder::memory(encode(opts))
                        : AudioEncoder(path.as<std::string>(), encode(opts))) {}
  void write(val a) { e.write(Input(a).view); }
  void finish() { e.finish(); }
  val bytes() {
    auto b = e.bytes();
    return copy_out(b.data(), b.size());
  }
};
struct Converter {
  AudioConverter c;
  explicit Converter(val o) : c(format(o)) {}
  val process(val a) { return block(c.process(Input(a).view)); }
  val finish() { return block(c.finish()); }
};
} // namespace
EMSCRIPTEN_BINDINGS(avioflow_module) {
  using namespace emscripten;
  class_<Decoder>("Decoder")
      .constructor<val, val>()
      .function("read", &Decoder::read)
      .function("readAll", &Decoder::all)
      .function("seek", &Decoder::seek)
      .function("info", &Decoder::info)
      .function("feed", &Decoder::feed)
      .function("finishInput", &Decoder::finish_input);
  class_<Encoder>("Encoder")
      .constructor<val, val>()
      .function("write", &Encoder::write)
      .function("finish", &Encoder::finish)
      .function("bytes", &Encoder::bytes);
  class_<Converter>("Converter")
      .constructor<val>()
      .function("process", &Converter::process)
      .function("finish", &Converter::finish);
  function(
      "convert", +[](val a, val o) {
        return block(convert_audio(Input(a).view, format(o)));
      });
  function(
      "probe", +[](std::string path) { return stream_info(probe(path)); });
  function(
      "transcode", +[](std::string a, std::string b, val o) {
        transcode_audio(a, b, encode(o));
      });
  function(
      "extract", +[](std::string a, std::string b, val o) {
        extract_audio(a, b, encode(o));
      });
  function(
      "replace", +[](std::string v, std::string a, std::string b, val o) {
        replace_audio(v, a, b, encode(o));
      });
  function(
      "append", +[](std::string v, std::string a, std::string b, val o) {
        append_audio(v, a, b, encode(o));
      });
  function(
      "capabilities", +[](int k) {
        auto r = val::object();
        for (auto &i : capabilities(k))
          r.set(i.name, i.description);
        return r;
      });
  function(
      "stats", +[]() {
        auto s = avf_audio_stats();
        auto r = val::object();
        r.set("wasmMemoryBytes", double(emscripten_get_heap_size()));
        r.set("buffersCreated", double(s.buffers_created));
        r.set("pcmBytesCopied", double(s.pcm_bytes_copied));
        r.set("conversionCalls", double(s.conversion_calls));
        return r;
      });
  function("setLogLevel", &avf_set_log_level);
}

#include <avioflow/avioflow.hpp>
#include <cmath>
#include <cstring>
#include <napi.h>

namespace {
using namespace avioflow;
using Args = const Napi::CallbackInfo &;
using Napi::Object;
using Napi::Value;

std::string text(Value v) {
  auto s = v.As<Napi::String>().Utf8Value();
  if (s.find('\0') != std::string::npos)
    throw std::invalid_argument("embedded null");
  return s;
}
Object options(Value v) {
  if (v.IsUndefined())
    return Object::New(v.Env());
  if (!v.IsObject() || v.IsArray())
    throw std::invalid_argument("expected options");
  return v.As<Object>();
}
int integer(Object o, const char *key, int fallback = 0) {
  auto value = o.Get(key);
  if (value.IsUndefined())
    return fallback;
  double n = value.As<Napi::Number>().DoubleValue();
  if (!std::isfinite(n) || n < 0 || n > INT32_MAX || std::floor(n) != n)
    throw std::invalid_argument(key);
  return static_cast<int>(n);
}
std::string str(Object o, const char *key) {
  auto v = o.Get(key);
  return v.IsUndefined() ? "" : text(v);
}
AudioFormat format(Object o) {
  static constexpr const char *types[] = {"auto", "u8",  "s16", "s32",
                                          "f32",  "f64", "s64"};
  auto type = str(o, "dtype");
  if (type.empty())
    type = "auto";
  for (int i = 0; i <= AVF_SAMPLE_FMT_S64; ++i)
    if (type == types[i])
      return {i, AVF_LAYOUT_INTERLEAVED, integer(o, "sampleRate"),
              integer(o, "channels")};
  throw std::invalid_argument("unsupported dtype");
}
TrackOptions encoding(Value value) {
  auto o = options(value);
  TrackOptions t;
  t.codec = str(o, "codec");
  t.container = str(o, "container");
  t.output = format(o);
  t.output.layout = AVF_LAYOUT_AUTO;
  t.bit_rate = integer(o, "bitRate");
  if (!o.Get("overwrite").IsUndefined())
    t.overwrite = o.Get("overwrite").As<Napi::Boolean>().Value();
  if (!o.Get("streamIndex").IsUndefined())
    t.stream_index = integer(o, "streamIndex");
  if (!o.Get("compressionLevel").IsUndefined())
    t.compression_level = integer(o, "compressionLevel");
  auto opts = options(o.Get("codecOptions"));
  auto keys = opts.GetPropertyNames();
  for (uint32_t i = 0; i < keys.Length(); i++) {
    auto k = text(keys.Get(i));
    t.codec_options.emplace(k, text(opts.Get(k)));
  }
  return t;
}
Value media(Napi::Env env, const MediaInfo &m) {
  auto result = Object::New(env);
  result.Set("container", m.container());
  result.Set("duration", m.duration());
  auto streams = Napi::Array::New(env, m.size());
  for (size_t i = 0; i < m.size(); ++i) {
    const auto &s = m.stream(i);
    auto o = Object::New(env);
    o.Set("index", s.index);
    o.Set("mediaType", s.media_type ? s.media_type : "");
    o.Set("codec", s.codec ? s.codec : "");
    o.Set("language", s.language ? s.language : "");
    o.Set("isDefault", bool(s.is_default));
    o.Set("channels", s.channels);
    o.Set("sampleRate", s.sample_rate);
    o.Set("duration", s.duration);
    o.Set("bitRate", double(s.bit_rate));
    streams.Set(i, o);
  }
  result.Set("streams", streams);
  return result;
}

constexpr napi_typedarray_type arrays[] = {
    napi_uint8_array,   napi_uint8_array,   napi_int16_array,
    napi_int32_array,   napi_float32_array, napi_float64_array,
    napi_bigint64_array};
Value audio(Napi::Env env, const AudioBuffer &b) {
  if (!b)
    return env.Null();
  auto data = Napi::ArrayBuffer::New(env, b.size_bytes());
  if (b.size_bytes())
    std::memcpy(data.Data(), b.view().planes[0], b.size_bytes());
  napi_value samples;
  if (napi_create_typedarray(env, arrays[b.format().dtype],
                             size_t(b.frames()) * b.channels(), data, 0,
                             &samples) != napi_ok)
    throw Napi::Error::New(env, "cannot allocate samples");
  auto result = Object::New(env);
  result.Set("samples", samples);
  result.Set("channels", b.channels());
  result.Set("sampleRate", b.sample_rate());
  result.Set("frames", double(b.frames()));
  return result;
}
AudioView pcm(Value value) {
  auto o = options(value);
  int rate = integer(o, "sampleRate"), channels = integer(o, "channels", 1);
  auto a = o.Get("samples");
  if (!a.IsTypedArray())
    throw std::invalid_argument("expected PCM TypedArray");
  auto data = a.As<Napi::TypedArray>();
  for (int i = 1; i <= AVF_SAMPLE_FMT_S64; ++i) {
    if (arrays[i] != data.TypedArrayType())
      continue;
    if (channels <= 0 || channels > AVF_MAX_CHANNELS || rate <= 0 ||
        !data.ElementLength() || data.ElementLength() % channels)
      throw std::invalid_argument("invalid PCM frame");
    AudioView v{};
    v.format = {i, AVF_LAYOUT_INTERLEAVED, rate, channels, 0};
    v.frames = data.ElementLength() / channels;
    v.planes[0] =
        static_cast<uint8_t *>(data.ArrayBuffer().Data()) + data.ByteOffset();
    v.plane_bytes[0] = data.ByteLength();
    return v;
  }
  throw std::invalid_argument("unsupported PCM type");
}

// Each handle belongs to its JS environment. No persistent global JS
// references.
template <class T> class Handle {
  std::shared_ptr<std::shared_ptr<T>> state;

public:
  Object object;
  Handle(Napi::Env env, T value)
      : state(std::make_shared<std::shared_ptr<T>>(
            std::make_shared<T>(std::move(value)))),
        object(Object::New(env)) {
    object.Set("close",
               Napi::Function::New(env, [s = state](Args) { s->reset(); }));
  }
  template <class F> void method(const char *name, F fn) {
    object.Set(name, Napi::Function::New(object.Env(), [s = state, fn](Args i) {
                 auto handle = *s;
                 if (!handle)
                   throw std::logic_error("closed audio handle");
                 return fn(*handle, i);
               }));
  }
};
Napi::Uint8Array bytes(Value v) {
  if (v.IsArrayBuffer()) {
    auto b = v.As<Napi::ArrayBuffer>();
    return Napi::Uint8Array::New(v.Env(), b.ByteLength(), b, 0);
  }
  if (!v.IsTypedArray() ||
      v.As<Napi::TypedArray>().TypedArrayType() != napi_uint8_array)
    throw std::invalid_argument("expected Uint8Array or ArrayBuffer");
  return v.As<Napi::Uint8Array>();
}
AudioDecoder open(Value source, Object o) {
  DecodeOptions d(format(o));
  d.input_format = str(o, "inputFormat");
  d.input_sample_rate = integer(o, "inputSampleRate");
  d.input_channels = integer(o, "inputChannels");
  if (!o.Get("streamIndex").IsUndefined())
    d.stream_index = integer(o, "streamIndex");
  if (source.IsString())
    return AudioDecoder(text(source), d);
  if (source.IsNull())
    return AudioDecoder::stream(d);
  auto b = bytes(source);
  return AudioDecoder::memory(b.Data(), b.ByteLength(), d);
}
Value decoder(Args i) {
  Handle<AudioDecoder> h(i.Env(), open(i[0], options(i[1])));
  h.method("info",
           [](AudioDecoder &d, Args a) { return media(a.Env(), d.info()); });
  h.method("seek", [](AudioDecoder &d, Args a) {
    d.seek(a[0].As<Napi::Number>().DoubleValue());
  });
  h.method("read", [](AudioDecoder &d, Args a) {
    auto r = d.try_read();
    return r.status == ReadStatus::NeedInput ? a.Env().Undefined()
                                             : audio(a.Env(), r.buffer);
  });
  h.method("readAll", [](AudioDecoder &d, Args a) {
    return audio(a.Env(),
                 d.read_all(a[0].IsUndefined()
                                ? 0
                                : a[0].As<Napi::Number>().DoubleValue()));
  });
  h.method("feed", [](AudioDecoder &d, Args a) {
    auto b = bytes(a[0]);
    d.feed(b.Data(), b.ByteLength());
  });
  h.method("finishInput", [](AudioDecoder &d, Args) { d.finish_input(); });
  return h.object;
}
Value encoder(Args i) {
  auto o = encoding(i[1]);
  Handle<AudioEncoder> h(i.Env(), i[0].IsNull() ? AudioEncoder::memory(o)
                                                : AudioEncoder(text(i[0]), o));
  h.method("write", [](AudioEncoder &e, Args a) { e.write(pcm(a[0])); });
  h.method("finish", [](AudioEncoder &e, Args) { e.finish(); });
  h.method("bytes", [](AudioEncoder &e, Args a) {
    auto b = e.bytes();
    return Napi::Buffer<uint8_t>::Copy(a.Env(), b.data(), b.size());
  });
  return h.object;
}
Value converter(Args i) {
  Handle<AudioConverter> h(i.Env(), AudioConverter(format(options(i[0]))));
  h.method("process", [](AudioConverter &c, Args a) {
    return audio(a.Env(), c.process(pcm(a[0])));
  });
  h.method("finish", [](AudioConverter &c, Args a) {
    return audio(a.Env(), c.finish());
  });
  return h.object;
}
Object init(Napi::Env env, Object out) {
  auto add = [&](const char *name, auto f) {
    out.Set(name, Napi::Function::New(env, f, name));
  };
  add("AudioDecoder", decoder);
  add("AudioEncoder", encoder);
  add("AudioConverter", converter);
  add("probe", [](Args i) { return media(i.Env(), probe(text(i[0]))); });
  add("convertAudio", [](Args i) {
    auto f = format(options(i[1]));
    return audio(i.Env(), convert_audio(pcm(i[0]), f));
  });
  add("transcodeAudio",
      [](Args i) { transcode_audio(text(i[0]), text(i[1]), encoding(i[2])); });
  add("extractAudio",
      [](Args i) { extract_audio(text(i[0]), text(i[1]), encoding(i[2])); });
  add("replaceAudio", [](Args i) {
    replace_audio(text(i[0]), text(i[1]), text(i[2]), encoding(i[3]));
  });
  add("appendAudio", [](Args i) {
    append_audio(text(i[0]), text(i[1]), text(i[2]), encoding(i[3]));
  });
  add("capabilities", [](Args i) {
    auto k = text(i[0]);
    int kind = k == "decoders"   ? AVF_DECODERS
               : k == "encoders" ? AVF_ENCODERS
               : k == "muxers"   ? AVF_MUXERS
               : k == "demuxers" ? AVF_DEMUXERS
                                 : -1;
    if (kind < 0)
      throw std::invalid_argument("invalid capability");
    auto result = Object::New(i.Env());
    for (auto &item : capabilities(kind))
      result.Set(item.name, item.description);
    return result;
  });
  return out;
}
} // namespace
NODE_API_MODULE(avioflow, init)

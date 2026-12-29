#include <avioflow/c_api.h>
#include <jni.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#define PKG "io/github/lxp3/avioflow/"
#define JNI(name) Java_io_github_lxp3_avioflow_##name

namespace {
void check(int status) {
  if (status < 0)
    throw std::runtime_error(avf_last_error());
}
template <class F> auto call(JNIEnv *env, F fn) -> decltype(fn()) {
  try {
    return fn();
  } catch (const std::exception &e) {
    if (!env->ExceptionCheck())
      env->ThrowNew(env->FindClass(PKG "AvioflowException"), e.what());
    return decltype(fn())();
  }
}
template <class T> T required(T value) {
  if (!value)
    throw std::invalid_argument("missing JNI value");
  return value;
}
struct Fields {
  JNIEnv *env;
  jobject obj;
  jclass cls;
  Fields(JNIEnv *e, jobject o)
      : env(e), obj(required(o)), cls(required(e->GetObjectClass(o))) {}
  jfieldID field(const char *name, const char *type) const {
    return required(env->GetFieldID(cls, name, type));
  }
  int integer(const char *name) const {
    return env->GetIntField(obj, field(name, "I"));
  }
  jlong number(const char *name) const {
    return env->GetLongField(obj, field(name, "J"));
  }
  jobject object(const char *name, const char *type) const {
    return required(env->GetObjectField(obj, field(name, type)));
  }
};
struct Bytes {
  JNIEnv *env;
  jbyteArray array;
  size_t size;
  jbyte *ptr;
  Bytes(JNIEnv *e, jobject a)
      : env(e), array(static_cast<jbyteArray>(required(a))),
        size(e->GetArrayLength(array)),
        ptr(size ? required(e->GetByteArrayElements(array, nullptr))
                 : nullptr) {}
  Bytes(const Bytes &) = delete;
  ~Bytes() {
    if (ptr)
      env->ReleaseByteArrayElements(array, ptr, JNI_ABORT);
  }
  const uint8_t *data() const { return reinterpret_cast<const uint8_t *>(ptr); }
};
std::string text(JNIEnv *env, jobject value) {
  auto cls = required(env->FindClass("java/lang/String"));
  auto method =
      required(env->GetMethodID(cls, "getBytes", "(Ljava/lang/String;)[B"));
  auto charset = required(env->NewStringUTF("UTF-8"));
  auto raw = env->CallObjectMethod(required(value), method, charset);
  if (env->ExceptionCheck())
    throw std::runtime_error("UTF-8 conversion failed");
  std::string result;
  {
    Bytes b(env, raw);
    if (b.size)
      result.assign(reinterpret_cast<char *>(b.ptr), b.size);
  }
  env->DeleteLocalRef(raw);
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(charset);
  if (result.find('\0') != std::string::npos)
    throw std::invalid_argument("embedded NUL");
  return result;
}
AvfAudioFormat format(JNIEnv *env, jobject obj) {
  Fields f(env, obj);
  auto m = required(env->GetMethodID(f.cls, "type", "()I"));
  int type = env->CallIntMethod(obj, m);
  if (env->ExceptionCheck())
    throw std::runtime_error("invalid dtype");
  return {type, AVF_LAYOUT_INTERLEAVED, f.integer("sampleRate"),
          f.integer("channels"),
          static_cast<uint64_t>(f.number("channelMask"))};
}
struct PCM {
  Fields fields;
  Bytes bytes;
  AvfAudioView view{};
  PCM(JNIEnv *env, jobject a)
      : fields(env, a), bytes(env, fields.object("data", "[B")) {
    view.format = format(env, fields.object("format", "L" PKG "AudioFormat;"));
    view.frames = fields.integer("frames");
    view.planes[0] = bytes.data();
    view.plane_bytes[0] = bytes.size;
  }
};
jbyteArray array(JNIEnv *env, const uint8_t *p, size_t n) {
  if (n > INT32_MAX)
    throw std::length_error("Java array too large");
  auto a = required(env->NewByteArray(static_cast<jsize>(n)));
  if (n)
    env->SetByteArrayRegion(a, 0, static_cast<jsize>(n),
                            reinterpret_cast<const jbyte *>(p));
  return a;
}
template <class... Args>
jobject construct(JNIEnv *env, const char *name, const char *sig,
                  Args... args) {
  auto cls = required(env->FindClass(name));
  auto ctor = required(env->GetMethodID(cls, "<init>", sig));
  return required(env->NewObject(cls, ctor, args...));
}
jobject audio(JNIEnv *env, AvfAudioBuffer *b) {
  if (!b)
    return nullptr;
  std::unique_ptr<AvfAudioBuffer, decltype(&avf_audio_free)> owner(
      b, avf_audio_free);
  auto &v = *avf_audio_view(b);
  auto f = v.format;
  auto fmt =
      construct(env, PKG "AudioFormat", "(IIIJ)V", f.dtype, f.sample_rate,
                f.channels, static_cast<jlong>(f.channel_mask));
  return construct(env, PKG "Audio", "([BL" PKG "AudioFormat;)V",
                   array(env, v.planes[0], v.plane_bytes[0]), fmt);
}
jobject metadata(JNIEnv *env, AvfMediaInfo *p) {
  std::unique_ptr<AvfMediaInfo, decltype(&avf_media_free)> owner(
      p, avf_media_free);
  size_t n = avf_media_count(p);
  auto streams = required(
      env->NewObjectArray(static_cast<jsize>(n),
                          required(env->FindClass(PKG "StreamInfo")), nullptr));
  for (size_t i = 0; i < n; ++i) {
    if (env->PushLocalFrame(12) < 0)
      throw std::bad_alloc();
    auto &s = *avf_media_stream(p, i);
    auto str = [&](const char *s) {
      return required(env->NewStringUTF(s ? s : ""));
    };
    auto item = construct(
        env, PKG "StreamInfo",
        "(IZLjava/lang/String;Ljava/lang/String;Ljava/lang/String;IIJD)V",
        s.index, s.is_default, str(s.media_type), str(s.codec), str(s.language),
        s.sample_rate, s.channels, static_cast<jlong>(s.bit_rate), s.duration);
    env->SetObjectArrayElement(streams, static_cast<jsize>(i), item);
    env->PopLocalFrame(nullptr);
  }
  return construct(env, PKG "Metadata",
                   "(Ljava/lang/String;D[L" PKG "StreamInfo;)V",
                   env->NewStringUTF(avf_media_container(p)),
                   avf_media_duration(p), streams);
}
} // namespace

extern "C" {
JNIEXPORT jobject JNICALL JNI(Avioflow_probe)(JNIEnv *env, jclass,
                                              jstring path) {
  return call(env, [&] {
    AvfMediaInfo *p = nullptr;
    check(avf_probe(text(env, path).c_str(), &p));
    return metadata(env, p);
  });
}
JNIEXPORT jlong JNICALL JNI(AudioDecoder_open)(JNIEnv *env, jclass,
                                               jstring path, jbyteArray data,
                                               jobject opts) {
  return call(env, [&] {
    Fields f(env, opts);
    AvfDecodeOptions o = AVF_DECODE_OPTIONS_INIT;
    o.output = format(env, f.object("output", "L" PKG "AudioFormat;"));
    auto input = text(env, f.object("inputFormat", "Ljava/lang/String;"));
    o.input_format = input.empty() ? nullptr : input.c_str();
    o.input_sample_rate = f.integer("inputSampleRate");
    o.input_channels = f.integer("inputChannels");
    o.stream_index = f.integer("streamIndex");
    o.select_stream = o.stream_index != -1;
    AvfDecoder *d = nullptr;
    if (path)
      check(avf_decoder_open(text(env, path).c_str(), &o, &d));
    else if (data) {
      Bytes b(env, data);
      check(avf_decoder_memory(b.data(), b.size, 0, &o, &d));
    } else
      check(avf_decoder_stream(&o, &d));
    return reinterpret_cast<jlong>(d);
  });
}
JNIEXPORT void JNICALL JNI(AudioDecoder_push)(JNIEnv *env, jclass, jlong h,
                                              jbyteArray data) {
  call(env, [&] {
    auto d = reinterpret_cast<AvfDecoder *>(h);
    if (data) {
      Bytes b(env, data);
      check(avf_decoder_feed(d, b.data(), b.size));
    } else
      check(avf_decoder_finish_input(d));
  });
}
JNIEXPORT void JNICALL JNI(AudioDecoder_position)(JNIEnv *env, jclass, jlong h,
                                                  jdouble t) {
  call(env,
       [&] { check(avf_decoder_seek(reinterpret_cast<AvfDecoder *>(h), t)); });
}
JNIEXPORT jobject JNICALL JNI(AudioDecoder_metadata)(JNIEnv *env, jclass,
                                                     jlong h) {
  return call(env, [&] {
    AvfMediaInfo *p = nullptr;
    check(avf_decoder_info(reinterpret_cast<AvfDecoder *>(h), &p));
    return metadata(env, p);
  });
}
JNIEXPORT jobject JNICALL JNI(AudioDecoder_decode)(JNIEnv *env, jclass, jlong h,
                                                   jboolean all, jdouble stop) {
  return call(env, [&]() -> jobject {
    auto d = reinterpret_cast<AvfDecoder *>(h);
    AvfAudioBuffer *b = nullptr;
    int status =
        all ? avf_decoder_read_all(d, stop, &b) : avf_decoder_read(d, &b);
    if (status == AVF_NEED_INPUT) {
      env->ThrowNew(env->FindClass(PKG "AudioDecoder$NeedInputException"),
                    "decoder needs input");
      return nullptr;
    }
    check(status);
    return audio(env, b);
  });
}
JNIEXPORT void JNICALL JNI(AudioDecoder_free)(JNIEnv *, jobject, jlong h) {
  avf_decoder_free(reinterpret_cast<AvfDecoder *>(h));
}
JNIEXPORT jlong JNICALL JNI(AudioEncoder_open)(JNIEnv *env, jclass,
                                               jstring path, jobject opts,
                                               jobjectArray pairs) {
  return call(env, [&] {
    Fields f(env, opts);
    AvfEncodeOptions o = AVF_ENCODE_OPTIONS_INIT;
    o.output = format(env, f.object("output", "L" PKG "AudioFormat;"));
    o.output.layout = AVF_LAYOUT_AUTO;
    auto codec = text(env, f.object("codec", "Ljava/lang/String;"));
    auto container = text(env, f.object("container", "Ljava/lang/String;"));
    o.codec = codec.empty() ? nullptr : codec.c_str();
    o.container = container.empty() ? nullptr : container.c_str();
    o.overwrite = env->GetBooleanField(opts, f.field("overwrite", "Z"));
    o.bit_rate = f.number("bitRate");
    o.compression_level = f.integer("compressionLevel");
    std::vector<std::string> strings(env->GetArrayLength(required(pairs)));
    for (size_t i = 0; i < strings.size(); i++) {
      auto item = env->GetObjectArrayElement(pairs, static_cast<jsize>(i));
      strings[i] = text(env, item);
      env->DeleteLocalRef(item);
    }
    std::vector<AvfCodecOption> items;
    for (size_t i = 1; i < strings.size(); i += 2)
      items.push_back({strings[i - 1].c_str(), strings[i].c_str()});
    o.codec_options = items.data();
    o.codec_option_count = items.size();
    AvfEncoder *p = nullptr;
    check(avf_encoder_open(path ? text(env, path).c_str() : nullptr, &o, &p));
    return reinterpret_cast<jlong>(p);
  });
}
JNIEXPORT void JNICALL JNI(AudioEncoder_encode)(JNIEnv *env, jclass, jlong h,
                                                jobject a) {
  call(env, [&] {
    PCM v(env, a);
    check(avf_encoder_write(reinterpret_cast<AvfEncoder *>(h), &v.view));
  });
}
JNIEXPORT void JNICALL JNI(AudioEncoder_flush)(JNIEnv *env, jclass, jlong h) {
  call(env,
       [&] { check(avf_encoder_finish(reinterpret_cast<AvfEncoder *>(h))); });
}
JNIEXPORT jbyteArray JNICALL JNI(AudioEncoder_output)(JNIEnv *env, jclass,
                                                      jlong h) {
  return call(env, [&] {
    size_t n = 0;
    auto p = avf_encoder_bytes(reinterpret_cast<AvfEncoder *>(h), &n);
    if (!p)
      throw std::logic_error("finish memory encoder first");
    return array(env, p, n);
  });
}
JNIEXPORT void JNICALL JNI(AudioEncoder_free)(JNIEnv *, jobject, jlong h) {
  avf_encoder_free(reinterpret_cast<AvfEncoder *>(h));
}
JNIEXPORT jlong JNICALL JNI(AudioConverter_open)(JNIEnv *env, jclass,
                                                 jobject target) {
  return call(env, [&] {
    AvfConverter *p = nullptr;
    check(avf_converter_new(format(env, target), &p));
    return reinterpret_cast<jlong>(p);
  });
}
JNIEXPORT jobject JNICALL JNI(AudioConverter_convert)(JNIEnv *env, jclass,
                                                      jlong h, jobject a) {
  return call(env, [&] {
    PCM v(env, a);
    AvfAudioBuffer *b = nullptr;
    check(avf_converter_process(reinterpret_cast<AvfConverter *>(h), &v.view,
                                &b));
    return audio(env, b);
  });
}
JNIEXPORT jobject JNICALL JNI(AudioConverter_flush)(JNIEnv *env, jclass,
                                                    jlong h) {
  return call(env, [&] {
    AvfAudioBuffer *b = nullptr;
    check(avf_converter_finish(reinterpret_cast<AvfConverter *>(h), &b));
    return audio(env, b);
  });
}
JNIEXPORT void JNICALL JNI(AudioConverter_free)(JNIEnv *, jobject, jlong h) {
  avf_converter_free(reinterpret_cast<AvfConverter *>(h));
}
JNIEXPORT jobject JNICALL JNI(Avioflow_convertAudio)(JNIEnv *env, jclass,
                                                     jobject a,
                                                     jobject target) {
  return call(env, [&] {
    PCM v(env, a);
    AvfAudioBuffer *b = nullptr;
    check(avf_convert_audio(&v.view, format(env, target), &b));
    return audio(env, b);
  });
}
}

#include <atomic>
#include <avioflow/avioflow.hpp>
#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;
using namespace avioflow;
using namespace pybind11::literals;

namespace {
py::dtype numpy_type(int type) {
  switch (type) {
  case AVF_SAMPLE_FMT_U8:
    return py::dtype::of<uint8_t>();
  case AVF_SAMPLE_FMT_S16:
    return py::dtype::of<int16_t>();
  case AVF_SAMPLE_FMT_S32:
    return py::dtype::of<int32_t>();
  case AVF_SAMPLE_FMT_S64:
    return py::dtype::of<int64_t>();
  case AVF_SAMPLE_FMT_F32:
    return py::dtype::of<float>();
  case AVF_SAMPLE_FMT_F64:
    return py::dtype::of<double>();
  default:
    throw py::type_error("unsupported PCM dtype");
  }
}
int sample_type(py::dtype dtype) {
  for (int t = AVF_SAMPLE_FMT_U8; t <= AVF_SAMPLE_FMT_S64; ++t)
    if (dtype.equal(numpy_type(t)))
      return t;
  throw py::type_error(
      "expected native uint8, int16, int32, int64, float32 or float64 PCM");
}
AudioView view(const py::array &a, int rate) {
  if (a.ndim() != 1 && a.ndim() != 2)
    throw py::value_error("expected (frames,) or (frames, channels)");
  auto channels = a.ndim() == 1 ? 1 : a.shape(1);
  if (channels < 1 || channels > AVF_MAX_CHANNELS)
    throw py::value_error("invalid channels");
  if (!(a.flags() & py::array::c_style))
    throw py::value_error("expected contiguous PCM");
  AudioView v{};
  v.format = {sample_type(a.dtype()), AVF_LAYOUT_INTERLEAVED, rate,
              int(channels), 0};
  v.frames = a.shape(0);
  v.planes[0] = static_cast<const uint8_t *>(a.data());
  v.plane_bytes[0] = a.nbytes();
  return v;
}
py::object block(AudioBuffer b) {
  if (!b)
    return py::none();
  const auto &v = b.view();
  auto rate = b.sample_rate();
  auto owner = py::cast(std::move(b));
  py::array a(
      numpy_type(v.format.dtype),
      std::vector<py::ssize_t>{py::ssize_t(v.frames), v.format.channels},
      v.planes[0], owner);
  return py::make_tuple(a, rate);
}
py::dict metadata(const MediaInfo &m) {
  py::list streams;
  for (size_t i = 0; i < m.size(); ++i) {
    const auto &s = m.stream(i);
    streams.append(py::dict(
        "index"_a = s.index, "media_type"_a = s.media_type, "codec"_a = s.codec,
        "language"_a = s.language, "is_default"_a = bool(s.is_default),
        "sample_rate"_a = s.sample_rate, "channels"_a = s.channels,
        "bit_rate"_a = s.bit_rate, "duration"_a = s.duration));
  }
  return py::dict("container"_a = m.container(), "duration"_a = m.duration(),
                  "streams"_a = streams);
}
template <class F> auto bytes_view(py::buffer data, F fn) {
  auto b = data.request();
  if (!PyBuffer_IsContiguous(b.view(), 'C'))
    throw py::value_error("expected contiguous bytes");
  return fn(static_cast<const uint8_t *>(b.ptr), size_t(b.size * b.itemsize));
}
TrackOptions encoding(std::string codec, std::string container,
                      int64_t bit_rate, bool overwrite,
                      std::optional<int> stream_index, AudioFormat output,
                      std::optional<int> level,
                      std::map<std::string, std::string> options) {
  TrackOptions o;
  o.codec = codec;
  o.container = container;
  o.bit_rate = bit_rate;
  o.compression_level = level;
  o.codec_options = std::move(options);
  o.overwrite = overwrite;
  o.stream_index = stream_index;
  o.output = output;
  o.output.layout = AVF_LAYOUT_AUTO;
  return o;
}
template <class F> auto unlocked(F fn) {
  py::gil_scoped_release release;
  return fn();
}

template <class T> struct Instance {
  T source;
  std::atomic_flag busy = ATOMIC_FLAG_INIT;
  explicit Instance(T value) : source(std::move(value)) {}
  template <class F> auto run(F fn) {
    if (busy.test_and_set())
      throw std::runtime_error("avioflow instance is busy");
    struct Reset {
      std::atomic_flag &flag;
      ~Reset() { flag.clear(); }
    } reset{busy};
    return unlocked([&] { return fn(source); });
  }
};
using Decoder = Instance<AudioDecoder>;
using Encoder = Instance<AudioEncoder>;
using Converter = Instance<AudioConverter>;
using Capture = Instance<AudioCapture>;
} // namespace
PYBIND11_MODULE(_avioflow, m) {
  py::register_exception<Error>(m, "Error", PyExc_RuntimeError);
  py::class_<AudioBuffer>(m, "_Buffer");
  py::class_<AudioFormat>(m, "Format")
      .def(py::init([](py::object dtype, int rate, int channels) {
        int type =
            dtype.is_none() ? 0 : sample_type(py::dtype::from_args(dtype));
        return AudioFormat(type, AVF_LAYOUT_INTERLEAVED, rate, channels);
      }));
  py::class_<DecodeOptions>(m, "DecodeOptions")
      .def(py::init([](AudioFormat f, std::string fmt, int rate, int channels,
                       std::optional<int> index) {
        DecodeOptions o(f);
        o.input_format = fmt;
        o.input_sample_rate = rate;
        o.input_channels = channels;
        o.stream_index = index;
        return o;
      }));
  py::class_<TrackOptions>(m, "EncodeOptions").def(py::init(&encoding));
  py::class_<Decoder>(m, "Decoder")
      .def(py::init([](const std::string &path, const DecodeOptions &o) {
        py::gil_scoped_release release;
        return std::make_unique<Decoder>(AudioDecoder(path, o));
      }))
      .def_static("memory",
                  [](py::buffer b, const DecodeOptions &o) {
                    return bytes_view(b, [&](auto p, size_t n) {
                      return unlocked([&] {
                        return std::make_unique<Decoder>(
                            AudioDecoder::memory(p, n, o));
                      });
                    });
                  })
      .def_static(
          "stream",
          [](const DecodeOptions &o) {
            return std::make_unique<Decoder>(AudioDecoder::stream(o));
          },
          py::call_guard<py::gil_scoped_release>())
      .def_static(
          "device",
          [](const std::string &backend, const std::string &name,
             const DecodeOptions &o) {
            return std::make_unique<Decoder>(
                AudioDecoder::device(backend, name, o));
          },
          py::call_guard<py::gil_scoped_release>())
      .def("feed",
           [](Decoder &d, py::buffer b) {
             bytes_view(b, [&](auto p, size_t n) {
               d.run([&](auto &s) { s.feed(p, n); });
             });
           })
      .def("finish_input",
           [](Decoder &d) { d.run([](auto &s) { s.finish_input(); }); })
      .def("info",
           [](Decoder &d) {
             return metadata(d.run([](auto &s) { return s.info(); }));
           })
      .def("seek",
           [](Decoder &d, double seconds) {
             d.run([&](auto &s) { s.seek(seconds); });
           })
      .def("read",
           [](Decoder &d) {
             auto r = d.run([](auto &s) { return s.try_read(); });
             if (r.status == ReadStatus::NeedInput)
               return py::object(py::ellipsis());
             return block(std::move(r.buffer));
           })
      .def("read_all", [](Decoder &d, double stop) {
        return block(d.run([&](auto &s) { return s.read_all(stop); }));
      });
  py::class_<Encoder>(m, "Encoder")
      .def(py::init([](std::optional<std::string> path, const TrackOptions &o) {
        py::gil_scoped_release release;
        return std::make_unique<Encoder>(path ? AudioEncoder(*path, o)
                                              : AudioEncoder::memory(o));
      }))
      .def("write",
           [](Encoder &e, py::array a, int rate) {
             auto v = view(a, rate);
             e.run([&](auto &s) { s.write(v); });
           })
      .def("finish", [](Encoder &e) { e.run([](auto &s) { s.finish(); }); })
      .def("bytes", [](Encoder &e) {
        auto b = e.run([](auto &s) { return s.bytes(); });
        return py::bytes(reinterpret_cast<const char *>(b.data()), b.size());
      });
  py::class_<Converter>(m, "Converter")
      .def(py::init([](AudioFormat f) {
        py::gil_scoped_release release;
        return std::make_unique<Converter>(AudioConverter(f));
      }))
      .def("process",
           [](Converter &c, py::array a, int rate) {
             auto v = view(a, rate);
             return block(c.run([&](auto &s) { return s.process(v); }));
           })
      .def("finish", [](Converter &c) {
        return block(c.run([](auto &s) { return s.finish(); }));
      });
  m.def("convert", [](py::array a, int rate, AudioFormat f) {
    auto v = view(a, rate);
    AudioBuffer out;
    {
      py::gil_scoped_release release;
      out = convert_audio(v, f);
    }
    return block(std::move(out));
  });
  m.def("load", [](const std::string &path, const DecodeOptions &o,
                   double start, double stop) {
    AudioBuffer out;
    {
      py::gil_scoped_release release;
      out = load_audio(path, o, start, stop);
    }
    return block(std::move(out));
  });
  m.def("probe", [](const std::string &path) {
    return metadata(unlocked([&] { return probe(path); }));
  });
  m.def(
      "transcode_audio",
      [](const std::string &a, const std::string &b, const TrackOptions &o) {
        transcode_audio(a, b, o);
      },
      py::call_guard<py::gil_scoped_release>());
  m.def("extract_audio", &extract_audio,
        py::call_guard<py::gil_scoped_release>());
  m.def("replace_audio", &replace_audio,
        py::call_guard<py::gil_scoped_release>());
  m.def("append_audio", &append_audio,
        py::call_guard<py::gil_scoped_release>());
  m.def("set_log_level", &avf_set_log_level);
  m.def("stats", [] {
    auto s = avf_audio_stats();
    return py::dict("buffers_created"_a = s.buffers_created,
                    "pcm_bytes_copied"_a = s.pcm_bytes_copied,
                    "conversion_calls"_a = s.conversion_calls);
  });
  m.def("capabilities", [](int kind) {
    py::dict result;
    for (auto &i : unlocked([&] { return capabilities(kind); }))
      result[py::str(i.name)] = i.description;
    return result;
  });
  m.def("devices", [](const std::string &backend) {
    py::dict result;
    for (auto &i : unlocked([&] { return devices(backend); }))
      result[py::str(i.name)] = i.description;
    return result;
  });
  py::class_<Capture>(m, "Capture")
      .def(py::init([](bool mic, std::optional<std::string> id, AudioFormat f,
                       int frame, int buffer) {
        py::gil_scoped_release release;
        CaptureOptions o(f);
        o.frame_ms = frame;
        o.buffer_ms = buffer;
        return std::make_unique<Capture>(id    ? AudioCapture::device(*id, o)
                                         : mic ? AudioCapture::microphone(o)
                                               : AudioCapture::system(o));
      }))
      .def_static(
          "devices",
          [] {
            py::list l;
            for (auto &d : unlocked([&] { return AudioCapture::devices(); }))
              l.append(py::dict("id"_a = d.id, "name"_a = d.name,
                                "source"_a = d.source == AVF_CAPTURE_SYSTEM
                                                 ? "system"
                                                 : "microphone"));
            return l;
          })
      .def("read",
           [](Capture &c) {
             return block(c.run([](auto &s) { return s.read(); }));
           })
      .def(
          "stop", [](Capture &c) { c.source.stop(); },
          py::call_guard<py::gil_scoped_release>())
      .def("info", [](Capture &c) {
        auto i = c.source.info();
        return py::dict("timestamp_us"_a = i.timestamp_us,
                        "dropped_frames"_a = i.dropped_frames,
                        "source_rate"_a = i.source_rate);
      });
}

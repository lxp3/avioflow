#include <avioflow/avioflow.hpp>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
using namespace avioflow;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error("failed: " #x);                                 \
  } while (0)
template <class F> void rejects(F f) {
  try {
    f();
  } catch (const Error &) {
    return;
  }
  throw std::runtime_error("expected failure");
}
void formats() {
  for (int channels : {1, 2, 6, 8, 16}) {
    std::vector<int16_t> pcm(777 * channels);
    for (size_t i = 0; i < pcm.size(); i++)
      pcm[i] = int16_t((i % 127) * 256);
    AudioView v{};
    v.format = AudioFormat(AVF_SAMPLE_FMT_S16, AVF_LAYOUT_INTERLEAVED, 48000,
                           channels);
    v.frames = 777;
    v.planes[0] = reinterpret_cast<uint8_t *>(pcm.data());
    v.plane_bytes[0] = pcm.size() * 2;
    for (int type = AVF_SAMPLE_FMT_U8; type <= AVF_SAMPLE_FMT_S64; type++)
      for (int layout : {AVF_LAYOUT_PLANAR, AVF_LAYOUT_INTERLEAVED}) {
        auto out = convert_audio(v, AudioFormat(type, layout));
        CHECK(out.frames() == 777 && out.format().dtype == type &&
              out.format().layout == layout);
        auto back = convert_audio(out.view(), v.format);
        CHECK(back.frames() == 777 &&
              !std::memcmp(pcm.data(), back.data<int16_t>(), pcm.size() * 2));
      }
    v.plane_bytes[0]--;
    rejects([&] { convert_audio(v, AudioFormat()); });
  }
}
void raw() {
  DecodeOptions o;
  o.input_format = "s16le";
  o.input_sample_rate = 16000;
  o.input_channels = 2;
  auto d = AudioDecoder::stream(o);
  CHECK(d.try_read().status == ReadStatus::NeedInput);
  uint8_t data[] = {1, 0, 2, 0, 3, 0, 4, 0};
  int n = 0;
  for (auto byte : data) {
    d.feed(&byte, 1);
    auto result = d.try_read();
    if (result.buffer) {
      CHECK(result.buffer.frames() == 1);
      CHECK(result.buffer.data<int16_t>()[0] == 2 * n + 1);
      ++n;
    }
  }
  d.finish_input();
  d.finish_input();
  CHECK(n == 2 && !d.read());
  rejects([&] { d.feed(data, 1); });
  auto truncated = AudioDecoder::stream(o);
  truncated.feed(data, 3);
  truncated.finish_input();
  rejects([&] { truncated.read(); });
}
void streaming(const std::string &path, const char *format, int padding = 0) {
  std::ifstream in(path, std::ios::binary);
  std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), {});
  auto original = load_audio(path);
  DecodeOptions opts;
  opts.input_format = format;
  auto d = AudioDecoder::stream(opts);
  int64_t count = 0;
  for (size_t pos = 0; pos < data.size();) {
    size_t n = std::min<size_t>(1 + (pos * 31) % 8192, data.size() - pos);
    d.feed(data.data() + pos, n);
    pos += n;
    while (true) {
      auto r = d.try_read();
      if (!r.buffer) {
        CHECK(r.status == ReadStatus::NeedInput);
        break;
      }
      count += r.buffer.frames();
    }
  }
  d.finish_input();
  while (auto b = d.read())
    count += b.frames();
  std::cerr << format << " streamed " << count << " reference "
            << original.frames() << '\n';
  CHECK(count == original.frames() + padding);
}
int main(int argc, char **argv) try {
  CHECK(argc == 2);
  std::string dir = std::string(argv[1]) + "/";
  CHECK(!capabilities(AVF_DECODERS).empty());
  const uint8_t pcm[] = {0, 128, 255};
  auto mono = interleaved_view(pcm, 3, 16000, 1);
  auto samples = convert_audio(mono, AudioFormat::planar<int16_t>());
  CHECK(samples.data<int16_t>()[1] == 0);
  auto u8 = load_audio<uint8_t>(dir + "zh.wav");
  CHECK(u8.channels() == 1 && u8.sample_rate() == 16000 && u8.data<uint8_t>());
  formats();
  raw();
  auto mp3 = dir + "TownTheme.mp3";
  AudioDecoder mp3_reader(mp3);
  for (double t : {76.0, 1.25, 0.0}) {
    mp3_reader.seek(t);
    auto range = mp3_reader.read_all(t + 0.5);
    CHECK(range.frames() == 22050);
  }
  DecodeOptions native;
  native.output.dtype = AVF_SAMPLE_FMT_S16;
  auto before = avf_audio_stats();
  AudioDecoder reader(dir + "zh-s16.wav", native);
  while (auto b = reader.read()) {
    CHECK(b.format().dtype == AVF_SAMPLE_FMT_S16);
  }
  auto after = avf_audio_stats();
  CHECK(before.conversion_calls == after.conversion_calls &&
        before.pcm_bytes_copied == after.pcm_bytes_copied);
  auto path = dir + "zh-s16.wav";
  AudioDecoder d(path);
  auto first = d.read();
  auto source = first.data<int16_t>()[0];
  d.read();
  CHECK(first.data<int16_t>()[0] == source);
  auto full = load_audio(path);
  for (int begin : {100, 50000, 0, 100}) {
    d.seek(begin / 16000.0);
    auto b = d.read_all((begin + 100) / 16000.0);
    CHECK(b.frames() == 100);
    CHECK(!std::memcmp(b.data<int16_t>(), full.data<int16_t>() + begin, 200));
    auto next = d.read();
    CHECK(next.data<int16_t>()[0] == full.data<int16_t>()[begin + 100]);
  }
  rejects([&] { d.seek(std::numeric_limits<double>::infinity()); });
  DecodeOptions opts;
  opts.output = AudioFormat(AVF_SAMPLE_FMT_F32, AVF_LAYOUT_PLANAR, 22050, 2);
  auto converted = load_audio(path, opts);
  auto other = convert_audio(full.view(), opts.output);
  CHECK(converted.frames() == other.frames());
  CHECK(!std::memcmp(converted.data<float>(0), other.data<float>(0),
                     converted.frames() * 4));
  AudioConverter c(opts.output);
  auto block = c.process(full.view());
  int64_t total = block.frames();
  while (auto tail = c.finish())
    total += tail.frames();
  CHECK(total == other.frames());
  rejects([&] { c.process(full.view()); });
  auto part = load_audio(path, opts, 0.5, 1);
  CHECK(part.frames() == 11025);
  CHECK(!std::memcmp(part.data<float>(), converted.data<float>() + 11025,
                     11025 * 4));
  EncodeOptions enc;
  enc.container = "flac";
  enc.codec = "flac";
  auto e = AudioEncoder::memory(enc);
  d.seek(0);
  while (auto b = d.read())
    e.write(b.view());
  e.finish();
  e.finish();
  rejects([&] { e.write(full.view()); });
  auto bytes = e.bytes();
  auto mem = AudioDecoder::memory(bytes.data(), bytes.size());
  bytes.clear();
  auto roundtrip = mem.read_all();
  CHECK(roundtrip.frames() == full.frames());
  CHECK(!std::memcmp(roundtrip.data<int16_t>(), full.data<int16_t>(),
                     full.size_bytes()));
  streaming(path, "wav");
  streaming(dir + "zh.aac", "aac");
  CHECK(load_audio(dir + "zh.flac").frames() > 0);
  // FFmpeg 7.1 pipe input retains this fixture’s 437 trailing MP3 padding
  // samples.
  streaming(dir + "TownTheme.mp3", "mp3", 437);
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

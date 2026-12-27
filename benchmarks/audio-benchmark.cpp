#include <avioflow/avioflow.hpp>
#include <chrono>
#include <iostream>
#ifndef _WIN32
#include <sys/resource.h>
#endif
using namespace avioflow;
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point t) {
  return std::chrono::duration<double>(Clock::now() - t).count();
}
int main(int argc, char **argv) try {
  if (argc < 2 || argc > 3) {
    std::cerr << "audio-benchmark INPUT [EXTRACT_OUTPUT]\n";
    return 2;
  }
  for (auto fmt :
       {AudioFormat(),
        AudioFormat(AVF_SAMPLE_FMT_S16, AVF_LAYOUT_INTERLEAVED, 16000, 1),
        AudioFormat(AVF_SAMPLE_FMT_F32, AVF_LAYOUT_PLANAR)}) {
    DecodeOptions options;
    options.output = fmt;
    auto before = avf_audio_stats();
    auto start = Clock::now();
    AudioDecoder d(argv[1], options);
    auto a = d.read();
    auto first = elapsed(start);
    if (!a)
      return 1;
    int64_t samples = 0;
    size_t bytes = 0;
    int rate = a.format().sample_rate;
    while (a) {
      samples += a.frames();
      bytes += a.size_bytes();
      a = d.read();
    }
    auto seconds = elapsed(start);
    auto after = avf_audio_stats();
    std::cout << "dtype=" << fmt.dtype << " frames=" << samples
              << " first_ms=" << first * 1000 << " total_ms=" << seconds * 1000
              << " frames/s=" << samples / seconds
              << " realtime=" << samples / seconds / rate
              << " output_bytes=" << bytes
              << " buffers=" << after.buffers_created - before.buffers_created
              << " copied=" << after.pcm_bytes_copied - before.pcm_bytes_copied
              << " swr_calls="
              << after.conversion_calls - before.conversion_calls << "\n";
  }
  auto input = load_audio(argv[1]);
  auto start = Clock::now();
  auto encoder = AudioEncoder::memory();
  encoder.write(input.view());
  encoder.finish();
  std::cout << "encode_frames/s=" << input.frames() / elapsed(start) << "\n";
  if (argc == 3) {
    start = Clock::now();
    extract_audio(argv[1], argv[2]);
    std::cout << "extract_ms=" << elapsed(start) * 1000 << "\n";
  }
#ifndef _WIN32
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
  std::cout << "ru_maxrss=" << usage.ru_maxrss << "\n";
#endif
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

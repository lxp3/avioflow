#include <avioflow/avioflow.hpp>
#include <charconv>
#include <iostream>
#include <string_view>

using namespace avioflow;

int main(int argc, char **argv) try {
  if (argc == 2 && std::string_view(argv[1]) == "list") {
    for (const auto &device : AudioCapture::devices())
      std::cout << (device.source == AVF_CAPTURE_SYSTEM ? "system"
                                                        : "microphone")
                << '\t' << device.name << '\t' << device.id << '\n';
    return 0;
  }
  if (argc != 3 && argc != 4) {
    std::cerr
        << "capture-audio list\n"
           "capture-audio system|microphone|DEVICE_ID OUTPUT.wav [seconds]\n";
    return 2;
  }
  int seconds = 10;
  if (argc == 4) {
    std::string_view value(argv[3]);
    auto end = value.data() + value.size();
    auto result = std::from_chars(value.data(), end, seconds);
    if (result.ec != std::errc{} || result.ptr != end || seconds <= 0)
      throw std::invalid_argument("seconds must be a positive integer");
  }
  std::string source(argv[1]);
  auto capture = source == "system"       ? AudioCapture::system()
                 : source == "microphone" ? AudioCapture::microphone()
                                          : AudioCapture::device(source);
  AudioEncoder encoder(argv[2]);
  int64_t remaining = int64_t(seconds) * 16000;
  while (remaining > 0) {
    auto frame = capture.read();
    if (!frame)
      break;
    // A streaming ASR client can consume frame.data<float>() and frame.frames()
    // here.
    encoder.write(frame);
    remaining -= frame.frames();
  }
  capture.stop();
  encoder.finish();
  std::cout << "Dropped source frames: " << capture.info().dropped_frames
            << '\n';
  return 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

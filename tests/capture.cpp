#include "capture/capture.h"
#include <chrono>
#include <cmath>
#include <future>
#include <iostream>
using namespace avf;
#define CHECK(test)                                                            \
  do {                                                                         \
    if (!(test))                                                               \
      throw std::runtime_error(#test);                                         \
  } while (0)

namespace {
struct FakeSource final : CaptureSource {
  void stop() noexcept override { queue->stop(); }
};
AvfAudioFormat source_format{AVF_SAMPLE_FMT_F32, AVF_LAYOUT_INTERLEAVED, 48000,
                             2, 3};
std::shared_ptr<CaptureQueue> input;
void feed(const float *data, size_t frames) {
  auto *p = reinterpret_cast<const uint8_t *>(data);
  input->push(&p, frames);
}
void conversion() {
  AvfCaptureOptions o = AVF_CAPTURE_OPTIONS_INIT;
  AvfCapture capture(o);
  std::vector<float> audio(4800 * 2, 0.25f);
  for (int i = 0; i < 4800; i += 100)
    feed(audio.data() + 2 * i, 100);
  for (int i = 0; i < 4; ++i) {
    auto b = capture.read();
    CHECK(b && b->view.frames == 320);
    CHECK(b->view.format.sample_rate == 16000 && b->view.format.channels == 1);
    CHECK(b->view.format.dtype == AVF_SAMPLE_FMT_F32);
    // FFmpeg mixes floating-point stereo into mono with -3 dB per channel.
    CHECK(std::abs(reinterpret_cast<const float *>(b->view.planes[0])[200] -
                   0.25f * std::sqrt(2.f)) < 1e-4f);
    CHECK(capture.info().timestamp_us == 20000 * i);
  }
  // The next block starts at 100 ms plus 10 ms discarded by the ring.
  input->silence(24480);
  auto next = capture.read();
  CHECK(next->view.frames == 320 && capture.info().timestamp_us == 110000);
  CHECK(capture.info().dropped_frames == 960);
  capture.stop();
  capture.stop();
  CHECK(!capture.read());
}
void overflow() {
  AvfCaptureOptions o = AVF_CAPTURE_OPTIONS_INIT;
  o.output = source_format;
  o.buffer_ms = 20;
  AvfCapture capture(o);
  std::vector<float> audio(2 * 1920);
  for (size_t i = 0; i < audio.size(); ++i)
    audio[i] = float(i);
  feed(audio.data(), 700);
  feed(audio.data() + 1400, 500);
  auto b = capture.read();
  CHECK(b->view.frames == 960);
  CHECK(!std::memcmp(b->view.planes[0], audio.data() + 480,
                     960 * 2 * sizeof(float)));
  CHECK(capture.info().timestamp_us == 5000 &&
        capture.info().dropped_frames == 240);
  feed(audio.data(), 1920);
  b = capture.read();
  CHECK(capture.info().dropped_frames == 1200);
  CHECK(capture.info().timestamp_us == 45000);
  CHECK(!std::memcmp(b->view.planes[0], audio.data() + 1920,
                     960 * 2 * sizeof(float)));
  input->silence(960);
  b = capture.read();
  for (int i = 0; i < 1920; i++)
    CHECK(reinterpret_cast<const float *>(b->view.planes[0])[i] == 0);
}
void integer_output() {
  AvfCaptureOptions o = AVF_CAPTURE_OPTIONS_INIT;
  o.output = source_format;
  o.output.dtype = AVF_SAMPLE_FMT_S16;
  o.frame_ms = 5;
  AvfCapture capture(o);
  std::vector<float> audio(480 * 2, -0.5f);
  feed(audio.data(), 480);
  auto first = capture.read();
  CHECK(first->view.frames == 240 &&
        first->view.format.dtype == AVF_SAMPLE_FMT_S16);
  capture.stop();
  CHECK(!capture.read());
  CHECK(reinterpret_cast<const int16_t *>(first->view.planes[0])[479] ==
        -16384);
}
void planar() {
  source_format.layout = AVF_LAYOUT_PLANAR;
  AvfCaptureOptions o = AVF_CAPTURE_OPTIONS_INIT;
  o.output = source_format;
  o.frame_ms = 5;
  AvfCapture capture(o);
  source_format.layout = AVF_LAYOUT_INTERLEAVED;
  std::vector<float> a(480, 0.1f), b(480, 0.7f);
  const uint8_t *planes[] = {reinterpret_cast<uint8_t *>(a.data()),
                             reinterpret_cast<uint8_t *>(b.data())};
  input->push(planes, 480);
  for (int i = 0; i < 2; i++) {
    auto frame = capture.read();
    CHECK(frame->view.frames == 240);
    CHECK(!std::memcmp(frame->view.planes[0], a.data(), 240 * sizeof(float)));
    CHECK(!std::memcmp(frame->view.planes[1], b.data(), 240 * sizeof(float)));
  }
}
void cancellation() {
  AvfCaptureOptions o = AVF_CAPTURE_OPTIONS_INIT;
  AvfCapture capture(o);
  auto read = std::async(std::launch::async, [&] { return capture.read(); });
  auto status = read.wait_for(std::chrono::milliseconds(20));
  capture.stop();
  CHECK(status == std::future_status::timeout && !read.get());
  AvfCapture interrupted(o);
  input->fail("unplugged", 123);
  try {
    interrupted.read();
  } catch (const Error &error) {
    CHECK(error.status == AVF_ERROR_IO && error.native == 123);
    return;
  }
  throw std::runtime_error("device error missing");
}
} // namespace
namespace avf {
std::unique_ptr<CaptureSource> open_capture(const AvfCaptureOptions &o) {
  auto source = std::make_unique<FakeSource>();
  source->queue = input =
      std::make_shared<CaptureQueue>(source_format, o.buffer_ms);
  return source;
}
} // namespace avf
int main() try {
  conversion();
  overflow();
  integer_output();
  planar();
  cancellation();
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

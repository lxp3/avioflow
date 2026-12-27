#include "capture.h"
using namespace avf;

AvfCapture::AvfCapture(const AvfCaptureOptions &o) : converter(o.output) {
  require(o.source == AVF_CAPTURE_SYSTEM || o.source == AVF_CAPTURE_MICROPHONE,
          "invalid capture source");
  require(o.frame_ms > 0 && o.frame_ms <= 1000 && o.buffer_ms >= o.frame_ms &&
              o.buffer_ms <= 10000,
          "invalid capture durations");
  require(o.output.sample_rate >= 0 && o.output.sample_rate <= 768000,
          "invalid capture rate");
  resolve({AVF_SAMPLE_FMT_F32, AVF_LAYOUT_INTERLEAVED, 48000, 2, 0}, o.output);
  source = open_capture(o);
  output = resolve(source->queue->format, o.output);
  frame_size = std::max<int64_t>(
      1, (int64_t(output.sample_rate) * o.frame_ms + 500) / 1000);
}
void AvfCapture::stop() noexcept {
  std::call_once(stopped, [&] {
    source->queue->stop();
    source->stop();
  });
}
AvfCaptureInfo AvfCapture::info() const {
  return {timestamp.load(), source->queue->dropped(),
          source->queue->format.sample_rate};
}
Buffer AvfCapture::read() {
  auto &queue = *source->queue;
  if (queue.stopped())
    offset = pending.frames;
  auto block = allocate_frame(output, frame_size);
  auto v = view_of(*block);
  int filled = 0;
  while (filled < frame_size) {
    if (offset == pending.frames) {
      AvfAudioView input{};
      uint64_t loss;
      if (!queue.take(input, loss))
        return {};
      if (loss != dropped) {
        // Don't interpolate across a gap or join unrelated syllables in one
        // block.
        position = av_rescale(consumed + loss, output.sample_rate,
                              queue.format.sample_rate);
        filled = 0;
        dropped = loss;
        converter = AvfConverter(output);
      }
      consumed += input.frames;
      if (same(input.format, output))
        pending = input;
      else {
        converted = converter.process(input);
        pending = converted->view;
      }
      offset = 0;
    }
    auto &data = pending;
    int count =
        int(std::min<int64_t>(frame_size - filled, data.frames - offset));
    for (int i = 0; i < planes(output) && count; ++i) {
      auto stride = v.plane_bytes[i] / frame_size;
      std::memcpy(block->extended_data[i] + filled * stride,
                  data.planes[i] + offset * stride, count * stride);
    }
    filled += count;
    offset += count;
  }
  timestamp.store(av_rescale(position, 1000000, output.sample_rate));
  position += frame_size;
  return wrap(std::move(block));
}

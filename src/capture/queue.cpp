#include "audio/buffer.h"
#include "source.h"
#include <chrono>
#include <cstdio>

namespace avf {
CaptureQueue::CaptureQueue(AvfAudioFormat source, int ms) : format(source) {
  require(source.sample_rate > 0 && source.sample_rate <= 768000 &&
              source.channels > 0 && source.channels <= AVF_MAX_CHANNELS,
          "unsupported capture format");
  require(ms >= 1 && ms <= 10000, "invalid queue duration");
  planes = avf::planes(source);
  stride = av_get_bytes_per_sample(sample_format(source)) *
           (source.channels / planes);
  capacity = (int64_t(source.sample_rate) * ms + 999) / 1000;
  chunk = std::min(capacity, size_t((source.sample_rate + 99) / 100));
  require(capacity <= SIZE_MAX / planes / stride, "capture buffer too large");
  ring.resize(capacity * planes * stride);
  scratch.resize(chunk * planes * stride);
}
void CaptureQueue::push(const uint8_t *const *data, size_t frames) noexcept {
  if (!frames)
    return;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (closed)
      return;
    size_t skip = frames > capacity ? frames - capacity : 0;
    frames -= skip;
    size_t discard = size + frames > capacity ? size + frames - capacity : 0;
    head = (head + discard) % capacity;
    size -= discard;
    lost += skip + discard;
    size_t tail = (head + size) % capacity;
    size_t first = std::min(frames, capacity - tail);
    for (size_t p = 0; p < planes; ++p) {
      auto *base = ring.data() + p * capacity * stride;
      if (data) {
        auto *src = data[p] + skip * stride;
        std::memcpy(base + tail * stride, src, first * stride);
        if (first < frames)
          std::memcpy(base, src + first * stride, (frames - first) * stride);
      } else {
        int zero = format.dtype == AVF_SAMPLE_FMT_U8 ? 128 : 0;
        std::memset(base + tail * stride, zero, first * stride);
        std::memset(base, zero, (frames - first) * stride);
      }
    }
    size += frames;
  }
  changed.notify_one();
}
bool CaptureQueue::take(AvfAudioView &v, uint64_t &dropped) {
  std::unique_lock<std::mutex> lock(mutex);
  changed.wait(lock, [&] { return closed || size; });
  if (*error)
    throw Error(AVF_ERROR_IO, error, native_error);
  if (closed)
    return false;
  auto n = std::min(chunk, size);
  auto first = std::min(n, capacity - head);
  v.format = format;
  v.frames = n;
  for (size_t p = 0; p < planes; ++p) {
    auto *base = ring.data() + p * capacity * stride;
    auto *dst = scratch.data() + p * chunk * stride;
    std::memcpy(dst, base + head * stride, first * stride);
    if (first < n)
      std::memcpy(dst + first * stride, base, (n - first) * stride);
    v.planes[p] = dst;
    v.plane_bytes[p] = n * stride;
  }
  head = (head + n) % capacity;
  size -= n;
  dropped = lost;
  return true;
}
void CaptureQueue::fail(const char *reason, int code) noexcept {
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (closed)
      return;
    if (reason)
      std::snprintf(error, sizeof(error), "%s", reason);
    native_error = code;
    closed = true;
  }
  changed.notify_all();
}
void CaptureQueue::stop() noexcept { fail(nullptr); }
bool CaptureQueue::stopped() const noexcept {
  std::lock_guard<std::mutex> lock(mutex);
  return closed;
}
uint64_t CaptureQueue::dropped() const noexcept {
  std::lock_guard<std::mutex> lock(mutex);
  return lost;
}
} // namespace avf

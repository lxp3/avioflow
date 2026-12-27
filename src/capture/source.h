#pragma once
#include "api/error.h"
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

namespace avf {
// Planes in the ring have the same layout as the source. The producer never
// allocates or converts. Only one reader accesses the scratch block.
class CaptureQueue {
public:
  explicit CaptureQueue(AvfAudioFormat source, int buffer_ms);
  const AvfAudioFormat format;
  void push(const uint8_t *const *data, size_t frames) noexcept;
  void silence(size_t frames) noexcept { push(nullptr, frames); }
  bool take(AvfAudioView &block, uint64_t &dropped);
  void stop() noexcept;
  bool stopped() const noexcept;
  void fail(const char *reason, int native = 0) noexcept;
  uint64_t dropped() const noexcept;

private:
  mutable std::mutex mutex;
  std::condition_variable changed;
  std::vector<uint8_t> ring, scratch;
  size_t capacity, chunk, stride, planes, head = 0, size = 0;
  uint64_t lost = 0;
  bool closed = false;
  char error[256]{};
  int native_error = 0;
};
struct CaptureSource {
  std::shared_ptr<CaptureQueue> queue;
  virtual ~CaptureSource() = default;
  virtual void stop() noexcept = 0;
};
std::unique_ptr<CaptureSource> open_capture(const AvfCaptureOptions &);
void capture_devices(AvfCaptureVisitor, void *);
} // namespace avf

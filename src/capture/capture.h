#pragma once
#include "audio/converter.h"
#include "source.h"
#include <atomic>

struct AvfCapture {
  explicit AvfCapture(const AvfCaptureOptions &);
  ~AvfCapture() { stop(); }
  avf::Buffer read();
  void stop() noexcept;
  AvfCaptureInfo info() const;

private:
  std::unique_ptr<avf::CaptureSource> source;
  AvfAudioFormat output{};
  AvfConverter converter;
  avf::Buffer converted;
  AvfAudioView pending{};
  int64_t offset = 0, position = 0;
  int frame_size = 0;
  uint64_t dropped = 0, consumed = 0;
  std::atomic<int64_t> timestamp{0};
  std::once_flag stopped;
};

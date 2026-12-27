#pragma once
#include "ffmpeg/raii.h"
namespace avf {
struct ByteInput {
  std::vector<uint8_t> bytes;
  const uint8_t *borrowed = nullptr;
  size_t length = 0, pos = 0;
  bool push = false, closed = false;
  AVIOContext *io = nullptr;
  ~ByteInput();
  void attach(AVFormatContext &);
  void feed(const uint8_t *, size_t);
  size_t available() const { return length - pos; }
  const uint8_t *data() const { return borrowed ? borrowed : bytes.data(); }
  void compact();
};
} // namespace avf

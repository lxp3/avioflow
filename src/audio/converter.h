#pragma once
#include "buffer.h"
struct AvfConverter {
  explicit AvfConverter(AvfAudioFormat requested) : target(requested) {}
  avf::Buffer process(const AvfAudioView &);
  avf::Buffer finish();

private:
  avf::Buffer convert(const uint8_t *const *data, int count);
  AvfAudioFormat target, source{}, output{};
  avf::Swr context;
  bool finished = false;
};

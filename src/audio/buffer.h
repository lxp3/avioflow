#pragma once
#include "ffmpeg/raii.h"

namespace avf {
extern thread_local AvfAudioStats stats;
}
struct AvfAudioBuffer {
  AvfAudioBuffer() { ++avf::stats.buffers_created; }
  AvfAudioView view{};
  avf::Frame owner;
  std::vector<std::vector<uint8_t>> storage;
  void append(const AvfAudioView &);
};
namespace avf {
using Buffer = std::unique_ptr<AvfAudioBuffer>;
AVSampleFormat sample_format(AvfAudioFormat);
AvfAudioFormat describe(const AVFrame &);
AvfAudioFormat resolve(AvfAudioFormat input, AvfAudioFormat target);
bool same(AvfAudioFormat, AvfAudioFormat);
void layout(AVChannelLayout &, AvfAudioFormat);
void validate(const AvfAudioView &);
AvfAudioView slice(const AvfAudioView &, int64_t offset, int64_t count);
Frame allocate_frame(AvfAudioFormat, int count);
AvfAudioView view_of(const AVFrame &);
Buffer wrap(Frame);
Buffer copy(const AvfAudioView &);
inline int planes(AvfAudioFormat f) {
  return f.layout == AVF_LAYOUT_PLANAR ? f.channels : 1;
}
} // namespace avf

#pragma once
#include "io/input.h"
struct AvfMediaInfo {
  explicit AvfMediaInfo(const AVFormatContext &);
  std::string container;
  double duration;
  std::vector<AvfStreamInfo> streams;
  std::vector<std::string> languages;
};
namespace avf {
Input open_input(const char *path, const char *format = nullptr,
                 ByteInput *bytes = nullptr, int rate = 0, int channels = 0);
int select_audio_stream(AVFormatContext *, bool select, int index);
} // namespace avf

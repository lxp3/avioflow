#pragma once
#include "ffmpeg/raii.h"
namespace avf {
struct Muxer {
  explicit Muxer(const char *path, const AvfEncodeOptions &);
  ~Muxer();
  Muxer(const Muxer &) = delete;
  Muxer &operator=(const Muxer &) = delete;
  AVStream *add(const AVStream *source = nullptr);
  void start();
  void write(AVPacket *, AVStream *, AVRational);
  void finish();
  std::string path;
  AVFormatContext *ctx = nullptr;
  uint8_t *data = nullptr;
  int size = 0;
  bool overwrite;
};
void tracks(const char *video, const char *audio, const char *dest,
            AvfTrackOptions options, const AvfCodecOptions *params,
            bool transcode = false);
} // namespace avf

#pragma once
#include "api/error.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace avf {
inline void check(int result, const char *what, int code = AVF_ERROR_IO) {
  if (result >= 0)
    return;
  if (result == AVERROR(ENOMEM))
    throw std::bad_alloc();
  char reason[AV_ERROR_MAX_STRING_SIZE]{};
  av_strerror(result, reason, sizeof(reason));
  throw Error(code, std::string(what) + ": " + reason, result);
}
template <typename T> T *allocated(T *p) {
  if (!p)
    throw std::bad_alloc();
  return p;
}
template <auto Free> struct Deleter {
  template <class T> void operator()(T *p) const noexcept { Free(&p); }
};
using Frame = std::unique_ptr<AVFrame, Deleter<av_frame_free>>;
using Packet = std::unique_ptr<AVPacket, Deleter<av_packet_free>>;
using Codec = std::unique_ptr<AVCodecContext, Deleter<avcodec_free_context>>;
using Input = std::unique_ptr<AVFormatContext, Deleter<avformat_close_input>>;
using Swr = std::unique_ptr<SwrContext, Deleter<swr_free>>;
inline Frame frame() { return Frame(allocated(av_frame_alloc())); }
inline Packet packet() { return Packet(allocated(av_packet_alloc())); }
inline Codec codec(const AVCodec *c) {
  return Codec(allocated(avcodec_alloc_context3(c)));
}
inline int64_t samples(double seconds, int rate) {
  require(std::isfinite(seconds) && seconds >= 0 && rate > 0 &&
              seconds * rate < double(INT64_MAX),
          "invalid timestamp");
  return std::llround(seconds * rate);
}
inline int narrow(int64_t n) {
  require(n >= 0 && n <= INT_MAX, "sample count out of range");
  return static_cast<int>(n);
}
} // namespace avf

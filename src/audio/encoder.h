#pragma once
#include "converter.h"
#include "media/muxer.h"
#include <functional>

struct AvfEncoder {
  AvfEncoder(const char *, AvfEncodeOptions, const AvfCodecOptions *);
  void write(const AvfAudioView &);
  void finish();
  avf::Muxer mux;
  bool finished = false;
  std::function<void(int64_t)> before_packet;

private:
  void init(AvfAudioFormat);
  void submit(const AvfAudioView &);
  void drain_fifo(bool);
  void send(AVFrame *);
  AvfEncodeOptions options;
  avf::Codec encoder;
  AVStream *stream = nullptr;
  avf::Packet packet = avf::packet();
  std::unique_ptr<AVAudioFifo, decltype(&av_audio_fifo_free)> fifo{
      nullptr, av_audio_fifo_free};
  AvfAudioFormat input{}, output{};
  std::unique_ptr<AvfConverter> converter;
  int64_t pts = 0;
  bool failed = false;
};

#pragma once
#include "converter.h"
#include "media/demuxer.h"

struct AvfDecoder {
  explicit AvfDecoder(AvfDecodeOptions);
  void open(const char *path, const char *backend = nullptr);
  void stream();
  int read(avf::Buffer &);
  avf::Buffer read_all(double stop);
  void seek(double seconds);
  avf::ByteInput bytes;
  avf::Input input;

private:
  void init();
  int next_packet();
  avf::Buffer transform();
  AvfDecodeOptions options;
  std::string format;
  int index = 0, raw_stride = 0;
  avf::Codec decoder;
  avf::Packet packet = avf::packet();
  avf::Frame decoded = avf::frame();
  AvfAudioFormat source{};
  AvfConverter converter;
  avf::Buffer pending;
  avf::Buffer remainder;
  enum class State { Reading, DrainCodec, DrainConverter, Done };
  State state = State::Reading;
  int64_t position = 0;
  double start = 0;
  bool locate = false;
};

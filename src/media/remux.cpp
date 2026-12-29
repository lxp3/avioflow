#include "audio/decoder.h"
#include "audio/encoder.h"
#include "demuxer.h"
#include "muxer.h"
#include <filesystem>
namespace avf {
namespace {
int64_t origin(const AVStream &stream) {
  return stream.start_time == AV_NOPTS_VALUE
             ? 0
             : av_rescale_q(stream.start_time, stream.time_base,
                            AV_TIME_BASE_Q);
}
void shift(AVPacket &p, AVRational base, int64_t start) {
  int64_t offset = av_rescale_q(start, AV_TIME_BASE_Q, base);
  for (auto *ts : {&p.pts, &p.dts})
    if (*ts != AV_NOPTS_VALUE) {
      require((offset <= 0 || *ts >= INT64_MIN + offset) &&
                  (offset >= 0 || *ts <= INT64_MAX + offset),
              "timestamp overflow");
      *ts -= offset;
    }
}
struct VideoTracks {
  Input input;
  std::vector<AVStream *> mapping;
  Packet pkt = packet();
  int64_t start = 0, duration = INT64_MAX;
  VideoTracks(const char *path, Muxer &mux, bool append) {
    if (!path)
      return;
    input = open_input(path);
    auto *ctx = input.get();
    int video =
        av_find_best_stream(ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    require(video >= 0, "no video stream");
    auto *v = ctx->streams[video];
    start = origin(*v);
    if (v->duration > 0)
      duration = av_rescale_q(v->duration, v->time_base, AV_TIME_BASE_Q);
    else if (ctx->duration > 0)
      duration = ctx->duration;
    check(av_dict_copy(&mux.ctx->metadata, ctx->metadata, 0), "copy metadata");
    for (unsigned i = 0; i < ctx->nb_streams; ++i) {
      auto *s = ctx->streams[i];
      if (!append && s->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
        s->discard = AVDISCARD_ALL;
        mapping.push_back(nullptr);
      } else {
        mapping.push_back(mux.add(s));
      }
    }
  }
  void through(Muxer &mux, int64_t time) {
    if (!input)
      return;
    for (;;) {
      if (pkt->stream_index < 0 || (!pkt->size && !pkt->side_data_elems)) {
        int err = av_read_frame(input.get(), pkt.get());
        if (err == AVERROR_EOF) {
          input.reset();
          return;
        }
        check(err, "read video");
        auto i = pkt->stream_index;
        if (unsigned(i) >= mapping.size() || !mapping[i]) {
          av_packet_unref(pkt.get());
          continue;
        }
        shift(*pkt, input->streams[i]->time_base, start);
      }
      auto i = pkt->stream_index;
      auto base = input->streams[i]->time_base;
      auto ts = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pkt->pts;
      if (ts != AV_NOPTS_VALUE && av_rescale_q(ts, base, AV_TIME_BASE_Q) > time)
        return;
      mux.write(pkt.get(), mapping[i], base);
    }
  }
};
void protect_input(const char *path, const char *dest) {
  require(path && *path && dest && *dest, "paths required");
  std::error_code ec;
  require(std::strcmp(path, dest) &&
              !std::filesystem::equivalent(path, dest, ec),
          "output aliases input");
}
} // namespace
void tracks(const char *video, const char *audio, const char *dest,
            AvfTrackOptions opts, const AvfCodecOptions *params,
            bool transcode) {
  protect_input(audio, dest);
  if (video)
    protect_input(video, dest);
  require(opts.mode == AVF_APPEND || opts.mode == AVF_REPLACE,
          "invalid track mode");
  auto &options = opts.audio;
  if (transcode || options.codec) {
    AvfDecodeOptions d = AVF_DECODE_OPTIONS_INIT;
    d.select_stream = opts.select_stream;
    d.stream_index = opts.stream_index;
    AvfDecoder decoder(d);
    decoder.open(audio);
    AvfEncoder encoder(dest, options, params);
    VideoTracks tracks(video, encoder.mux, opts.mode == AVF_APPEND);
    encoder.before_packet = [&](int64_t ts) {
      tracks.through(encoder.mux, ts);
    };
    int64_t count = 0;
    Buffer b;
    for (;;) {
      int status = decoder.read(b);
      if (status == AVF_EOF)
        break;
      require(status == AVF_OK, "audio input blocked", AVF_ERROR_IO);
      auto v = b->view;
      if (tracks.duration != INT64_MAX) {
        int64_t end = av_rescale_q(tracks.duration, AV_TIME_BASE_Q,
                                   {1, v.format.sample_rate});
        if (count >= end)
          break;
        v = slice(v, 0, std::min(v.frames, end - count));
      }
      encoder.write(v);
      require(count <= INT64_MAX - v.frames, "audio timeline overflow");
      count += v.frames;
    }
    encoder.finish();
    return;
  }
  auto fmt = options.output;
  require((!params || (params->compression_level == -1 && !params->count)) &&
              !options.bit_rate && !fmt.dtype && !fmt.sample_rate &&
              !fmt.channels && !fmt.channel_mask &&
              fmt.layout == AVF_LAYOUT_AUTO,
          "choose an audio codec for conversion");
  auto input = open_input(audio);
  auto idx =
      select_audio_stream(input.get(), opts.select_stream, opts.stream_index);
  auto *source = input->streams[idx];
  Muxer mux(dest, options);
  VideoTracks tracks(video, mux, opts.mode == AVF_APPEND);
  auto *out = mux.add(source);
  if (video && opts.mode == AVF_APPEND)
    out->disposition &= ~AV_DISPOSITION_DEFAULT;
  else
    out->disposition |= AV_DISPOSITION_DEFAULT;
  mux.start();
  auto pkt = packet();
  auto base = source->time_base;
  while (true) {
    int err = av_read_frame(input.get(), pkt.get());
    if (err == AVERROR_EOF)
      break;
    check(err, "read audio");
    if (pkt->stream_index != idx) {
      av_packet_unref(pkt.get());
      continue;
    }
    shift(*pkt, base, origin(*source));
    auto ts = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pkt->pts;
    require(ts != AV_NOPTS_VALUE, "missing audio timestamps",
            AVF_ERROR_UNSUPPORTED);
    auto time = av_rescale_q(ts, base, AV_TIME_BASE_Q);
    if (time >= tracks.duration)
      break;
    tracks.through(mux, time);
    mux.write(pkt.get(), out, base);
  }
  tracks.through(mux, INT64_MAX);
  mux.finish();
}
} // namespace avf

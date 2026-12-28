#include "demuxer.h"
extern "C" {
#include <libavutil/avstring.h>
}
namespace avf {
Input open_input(const char *path, const char *format, ByteInput *bytes,
                 int rate, int channels) {
  require(bytes || (path && *path), "input path required");
  auto *demuxer = format ? av_find_input_format(format) : nullptr;
  require(!format || demuxer, "unknown input format", AVF_ERROR_UNSUPPORTED);
  auto channel_layout = std::to_string(channels) + "C";
  AVFormatContext *raw = nullptr;
  if (bytes) {
    raw = allocated(avformat_alloc_context());
    // Keep probing below the push queue's initial watermark. Some demuxers
    // otherwise consume a partial PCM packet when AVIO runs out of bytes.
    if (bytes->push)
      raw->probesize = 8192;
    try {
      bytes->attach(*raw);
    } catch (...) {
      avformat_free_context(raw);
      throw;
    }
  }
  AVDictionary *options = nullptr;
  if (rate > 0)
    av_dict_set_int(&options, "sample_rate", rate, 0);
  if (channels > 0)
    av_dict_set(&options, "ch_layout", channel_layout.c_str(), 0);
  int err = avformat_open_input(&raw, path, demuxer, &options);
  av_dict_free(&options);
  Input input(raw);
  check(err, "open input");
  check(avformat_find_stream_info(raw, nullptr), "probe streams");
  return input;
}
int select_audio_stream(AVFormatContext *ctx, bool select, int index) {
  if (!select)
    index = av_find_best_stream(ctx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  require(index >= 0 && unsigned(index) < ctx->nb_streams &&
              ctx->streams[index]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO,
          "no matching audio stream");
  for (unsigned i = 0; i < ctx->nb_streams; ++i)
    if (int(i) != index)
      ctx->streams[i]->discard = AVDISCARD_ALL;
#ifdef __EMSCRIPTEN__
  // MOV seeks to individual samples. Bypass AVIO's short forward reads
  // across video payloads; the browser caches adjacent audio samples.
  if (ctx->pb && (ctx->pb->seekable & AVIO_SEEKABLE_NORMAL) &&
      av_match_name("mov", ctx->iformat->name) &&
      av_find_best_stream(ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0) >= 0)
    ctx->pb->direct = 1;
#endif
  return index;
}
} // namespace avf
AvfMediaInfo::AvfMediaInfo(const AVFormatContext &ctx)
    : container(ctx.iformat->name),
      duration(ctx.duration > 0 ? double(ctx.duration) / AV_TIME_BASE : 0),
      languages(ctx.nb_streams) {
  for (unsigned i = 0; i < ctx.nb_streams; i++) {
    auto *s = ctx.streams[i];
    auto *p = s->codecpar;
    if (auto *lang = av_dict_get(s->metadata, "language", nullptr, 0))
      languages[i] = lang->value;
    auto *type = av_get_media_type_string(p->codec_type);
    streams.push_back(
        {s->index, !!(s->disposition & AV_DISPOSITION_DEFAULT),
         type ? type : "unknown", avcodec_get_name(p->codec_id),
         languages[i].c_str(), p->sample_rate, p->ch_layout.nb_channels,
         p->bit_rate,
         s->duration > 0 ? s->duration * av_q2d(s->time_base) : 0});
  }
}

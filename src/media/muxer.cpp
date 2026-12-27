#include "muxer.h"
#include <filesystem>
namespace avf {
Muxer::Muxer(const char *file, const AvfEncodeOptions &options)
    : path(file ? file : ""), overwrite(options.overwrite) {
  require(!file || *file, "empty destination");
  auto *name = options.container;
  if (!file && !name)
    name = "wav";
  check(avformat_alloc_output_context2(&ctx, nullptr, name, file),
        "select output container", AVF_ERROR_UNSUPPORTED);
}
Muxer::~Muxer() {
  if (ctx->pb) {
    if (path.empty())
      avio_close_dyn_buf(ctx->pb, &data);
    else
      avio_closep(&ctx->pb);
    ctx->pb = nullptr;
  }
  av_free(data);
  avformat_free_context(ctx);
}
AVStream *Muxer::add(const AVStream *source) {
  auto *out = allocated(avformat_new_stream(ctx, nullptr));
  if (source) {
    const auto id = source->codecpar->codec_id;
    require(avformat_query_codec(ctx->oformat, id, FF_COMPLIANCE_NORMAL) != 0,
            "codec incompatible with destination container",
            AVF_ERROR_UNSUPPORTED);
    check(avcodec_parameters_copy(out->codecpar, source->codecpar),
          "copy parameters");
    out->codecpar->codec_tag = 0;
    out->time_base = source->time_base;
    out->disposition = source->disposition;
    out->avg_frame_rate = source->avg_frame_rate;
    out->sample_aspect_ratio = source->sample_aspect_ratio;
    check(av_dict_copy(&out->metadata, source->metadata, 0),
          "copy track metadata");
  }
  return out;
}
void Muxer::start() {
  // A failed header must not leave an empty file behind.
  const bool create = !path.empty() && !std::filesystem::exists(path);
  if (path.empty())
    check(avio_open_dyn_buf(&ctx->pb), "open memory output");
  else {
    require(overwrite || create, "destination exists", AVF_ERROR_IO);
    check(avio_open(&ctx->pb, path.c_str(), AVIO_FLAG_WRITE), "open output");
  }
  ctx->flags |= AVFMT_FLAG_AUTO_BSF;
  int err = avformat_write_header(ctx, nullptr);
  if (err < 0 && create) {
    avio_closep(&ctx->pb);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
  }
  check(err, "write header", AVF_ERROR_UNSUPPORTED);
}
void Muxer::write(AVPacket *packet, AVStream *stream, AVRational base) {
  av_packet_rescale_ts(packet, base, stream->time_base);
  packet->stream_index = stream->index;
  packet->pos = -1;
  check(av_interleaved_write_frame(ctx, packet), "write packet");
}
void Muxer::finish() {
  check(av_write_trailer(ctx), "write trailer");
  avio_flush(ctx->pb);
  check(ctx->pb->error, "flush output");
  if (path.empty()) {
    size = avio_close_dyn_buf(ctx->pb, &data);
    ctx->pb = nullptr;
    check(size, "close memory output");
  } else
    check(avio_closep(&ctx->pb), "close output");
}
} // namespace avf

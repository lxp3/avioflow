#include "encoder.h"
using namespace avf;
AvfEncoder::AvfEncoder(const char *path, AvfEncodeOptions o,
                       const AvfCodecOptions *params)
    : mux(path, o), options(o) {
  require(o.bit_rate >= 0, "negative bit rate");
  require(!o.codec || *o.codec, "empty codec");
  auto *c = o.codec ? avcodec_find_encoder_by_name(o.codec)
                    : avcodec_find_encoder(mux.ctx->oformat->audio_codec);
  require(c && c->type == AVMEDIA_TYPE_AUDIO, "audio encoder unavailable",
          AVF_ERROR_UNSUPPORTED);
  encoder = codec(c);
  const AvfCodecOptions defaults = AVF_CODEC_OPTIONS_INIT;
  const auto &config = params ? *params : defaults;
  const bool opus = !std::strcmp(c->name, "libopus");
  const int level = config.compression_level;
  require(level >= -1 && (!opus || level <= 10), "invalid compression_level");
  if (level >= 0)
    encoder->compression_level = level;

  auto set = [&](const char *key, const char *value) {
    require(key && *key && value, "invalid codec option");
    int err = c->priv_class && encoder->priv_data
                  ? av_opt_set(encoder->priv_data, key, value, 0)
                  : AVERROR_OPTION_NOT_FOUND;
    if (err < 0)
      check(err, (std::string("codec option ") + key).c_str(),
            AVF_ERROR_INVALID_ARGUMENT);
  };
  require(!config.count || config.items, "missing codec options");
  for (size_t i = 0; i < config.count; ++i)
    set(config.items[i].key, config.items[i].value);
}
void AvfEncoder::init(AvfAudioFormat in) {
  auto *c = encoder->codec;
  input = in;
  output = resolve(in, options.output);
  encoder->sample_rate = output.sample_rate;
  encoder->time_base = {1, output.sample_rate};
  if (output.channel_mask)
    layout(encoder->ch_layout, output);
  else
    av_channel_layout_default(&encoder->ch_layout, output.channels);
  auto fmt = sample_format(output);
  const void *configs = nullptr;
  int count = 0;
  check(avcodec_get_supported_config(nullptr, c, AV_CODEC_CONFIG_SAMPLE_FORMAT,
                                     0, &configs, &count),
        "query encoder formats");
  if (configs) {
    auto *formats = static_cast<const AVSampleFormat *>(configs);
    auto accepts = [&](AVSampleFormat f) {
      return (!options.output.dtype ||
              av_get_packed_sample_fmt(f) == av_get_packed_sample_fmt(fmt)) &&
             (options.output.layout == AVF_LAYOUT_AUTO ||
              av_sample_fmt_is_planar(f) == av_sample_fmt_is_planar(fmt));
    };
    if (std::find(formats, formats + count, fmt) == formats + count) {
      auto *best = std::find_if(formats, formats + count, [&](auto f) {
        return accepts(f) &&
               av_get_packed_sample_fmt(f) == av_get_packed_sample_fmt(fmt);
      });
      if (best == formats + count)
        best = std::find_if(formats, formats + count, accepts);
      require(best != formats + count,
              "encoder does not accept requested format",
              AVF_ERROR_UNSUPPORTED);
      fmt = *best;
    }
  }
  encoder->sample_fmt = fmt;
  if (options.bit_rate)
    encoder->bit_rate = options.bit_rate;
  if (mux.ctx->oformat->flags & AVFMT_GLOBALHEADER)
    encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  check(avcodec_open2(encoder.get(), c, nullptr), "open audio encoder",
        AVF_ERROR_ENCODE);
  auto descriptor = frame();
  descriptor->format = fmt;
  descriptor->sample_rate = encoder->sample_rate;
  check(av_channel_layout_copy(&descriptor->ch_layout, &encoder->ch_layout),
        "encoder channel layout");
  output = describe(*descriptor);
  stream = mux.add();
  stream->time_base = encoder->time_base;
  check(avcodec_parameters_from_context(stream->codecpar, encoder.get()),
        "encoder parameters");
  // A default speaker mask on the encoder adds no PCM work when
  // the caller supplied only a channel count.
  auto pcm = input;
  if (!pcm.channel_mask && !options.output.channel_mask &&
      pcm.channels == output.channels)
    pcm.channel_mask = output.channel_mask;
  if (!same(pcm, output))
    converter = std::make_unique<AvfConverter>(output);
  if (encoder->frame_size > 0 &&
      !(c->capabilities & AV_CODEC_CAP_VARIABLE_FRAME_SIZE))
    fifo.reset(allocated(
        av_audio_fifo_alloc(fmt, output.channels, encoder->frame_size)));
  mux.start();
}
void AvfEncoder::send(AVFrame *a) {
  if (a) {
    a->pts = pts;
    require(pts <= INT64_MAX - a->nb_samples, "PTS overflow");
    pts += a->nb_samples;
  }
  check(avcodec_send_frame(encoder.get(), a), "send audio", AVF_ERROR_ENCODE);
  for (;;) {
    int err = avcodec_receive_packet(encoder.get(), packet.get());
    if (err == AVERROR_EOF || err == AVERROR(EAGAIN))
      break;
    check(err, "encode audio", AVF_ERROR_ENCODE);
    if (before_packet)
      before_packet(
          av_rescale_q(packet->dts, encoder->time_base, AV_TIME_BASE_Q));
    mux.write(packet.get(), stream, encoder->time_base);
  }
}
void AvfEncoder::drain_fifo(bool final) {
  int available;
  while ((available = av_audio_fifo_size(fifo.get())) > 0 &&
         (final || available >= encoder->frame_size)) {
    int n = std::min(available, encoder->frame_size);
    int size = (encoder->codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME)
                   ? n
                   : encoder->frame_size;
    auto a = allocate_frame(output, size);
    void *data[AVF_MAX_CHANNELS]{};
    for (int i = 0; i < planes(output); i++)
      data[i] = a->extended_data[i];
    require(av_audio_fifo_read(fifo.get(), data, n) == n, "FIFO read failed",
            AVF_ERROR_ENCODE);
    if (size > n)
      check(av_samples_set_silence(a->extended_data, n, size - n,
                                   output.channels, encoder->sample_fmt),
            "pad audio");
    send(a.get());
  }
}
void AvfEncoder::submit(const AvfAudioView &v) {
  if (!v.frames)
    return;
  int n = narrow(v.frames);
  if (fifo) {
    void *data[AVF_MAX_CHANNELS]{};
    for (int i = 0; i < planes(output); i++)
      data[i] = const_cast<uint8_t *>(v.planes[i]);
    require(n <= INT_MAX - av_audio_fifo_size(fifo.get()), "FIFO overflow");
    check(av_audio_fifo_write(fifo.get(), data, n), "write FIFO");
    drain_fifo(false);
  } else {
    // Non-refcounted input: libavcodec takes its own reference/copy on send.
    auto a = frame();
    layout(a->ch_layout, output);
    a->sample_rate = output.sample_rate;
    a->nb_samples = n;
    a->format = encoder->sample_fmt;
    int p = planes(output);
    if (p > AV_NUM_DATA_POINTERS)
      a->extended_data =
          static_cast<uint8_t **>(allocated(av_calloc(p, sizeof(uint8_t *))));
    for (int i = 0; i < p; ++i) {
      a->extended_data[i] = const_cast<uint8_t *>(v.planes[i]);
      if (i < AV_NUM_DATA_POINTERS)
        a->data[i] = a->extended_data[i];
    }
    a->linesize[0] = narrow(v.plane_bytes[0]);
    send(a.get());
  }
}
void AvfEncoder::write(const AvfAudioView &v) {
  require(!finished && !failed, "encoder closed", AVF_ERROR_INVALID_STATE);
  validate(v);
  failed = true;
  if (!stream)
    init(v.format);
  require(same(input, v.format), "encoder input changed");
  for (int64_t offset = 0; offset < v.frames;) {
    auto part = slice(v, offset, std::min<int64_t>(4096, v.frames - offset));
    if (converter)
      submit(converter->process(part)->view);
    else
      submit(part);
    offset += part.frames;
  }
  failed = false;
}
void AvfEncoder::finish() {
  if (finished)
    return;
  require(stream && !failed, "no valid encoder input",
          AVF_ERROR_INVALID_STATE);
  failed = true;
  if (converter)
    while (auto tail = converter->finish())
      submit(tail->view);
  if (fifo)
    drain_fifo(true);
  send(nullptr);
  if (before_packet)
    before_packet(INT64_MAX);
  mux.finish();
  finished = true;
  failed = false;
}

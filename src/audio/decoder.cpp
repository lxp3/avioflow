#include "decoder.h"
using namespace avf;
AvfDecoder::AvfDecoder(AvfDecodeOptions o)
    : options(o), format(o.input_format ? o.input_format : ""),
      converter(o.output) {
  require(!o.input_format || !format.empty(), "empty input format");
  require(o.input_channels >= 0 && o.input_channels <= AVF_MAX_CHANNELS &&
              o.input_sample_rate >= 0,
          "invalid source format");
  require(!o.select_stream || o.stream_index >= 0, "negative stream index");
  resolve({AVF_SAMPLE_FMT_F32, AVF_LAYOUT_PLANAR, 48000,
           o.output.channels ? o.output.channels : 1, 0},
          o.output);
}
void AvfDecoder::open(const char *path, const char *backend) {
  input = open_input(path,
                     backend          ? backend
                     : format.empty() ? nullptr
                                      : format.c_str(),
                     path ? nullptr : &bytes, options.input_sample_rate,
                     options.input_channels);
  init();
}
void AvfDecoder::init() {
  index = audio_index(input.get(), options.select_stream, options.stream_index);
  for (unsigned i = 0; i < input->nb_streams; i++)
    if (int(i) != index)
      input->streams[i]->discard = AVDISCARD_ALL;
  auto *s = input->streams[index];
  auto *c = avcodec_find_decoder(s->codecpar->codec_id);
  require(c, "audio decoder unavailable", AVF_ERROR_UNSUPPORTED);
  decoder = codec(c);
  check(avcodec_parameters_to_context(decoder.get(), s->codecpar),
        "configure decoder");
  decoder->pkt_timebase = s->time_base;
  check(avcodec_open2(decoder.get(), c, nullptr), "open decoder",
        AVF_ERROR_DECODE);
}
void AvfDecoder::stream() {
  require(!format.empty(), "stream input requires a format");
  bytes.push = true;
  auto *demux = av_find_input_format(format.c_str());
  require(demux, "unsupported stream format", AVF_ERROR_UNSUPPORTED);
  // Raw PCM is already packetized by the sample stride. Avoid probing
  // and let libavcodec handle endianness, sign and bit depth.
  auto *c = avcodec_find_decoder_by_name(("pcm_" + format).c_str());
  if (!c)
    return;
  require(options.input_channels && options.input_sample_rate,
          "PCM requires rate and channels");
  require(!options.select_stream || options.stream_index == 0,
          "invalid PCM stream index");
  raw_stride = av_get_bits_per_sample(c->id) * options.input_channels / 8;
  require(raw_stride > 0, "invalid PCM stride");
  decoder = codec(c);
  decoder->sample_rate = options.input_sample_rate;
  av_channel_layout_default(&decoder->ch_layout, options.input_channels);
  check(avcodec_open2(decoder.get(), c, nullptr), "open PCM decoder",
        AVF_ERROR_DECODE);
}
int AvfDecoder::next_packet() {
  if (raw_stride) {
    int n = int(std::min<size_t>(4096, bytes.available() / raw_stride)) *
            raw_stride;
    if (!n) {
      if (!bytes.closed)
        return AVERROR(EAGAIN);
      require(!bytes.available(), "truncated PCM sample", AVF_ERROR_DECODE);
      return AVERROR_EOF;
    }
    check(av_new_packet(packet.get(), n), "allocate PCM packet");
    std::memcpy(packet->data, bytes.data() + bytes.pos, n);
    bytes.pos += n;
    return 0;
  }
  if (bytes.push) {
    auto *pb = input->pb;
    if (pb->error == AVERROR(EAGAIN)) {
      pb->error = 0;
      pb->eof_reached = 0;
    }
    if (!bytes.closed &&
        bytes.available() + size_t(pb->buf_end - pb->buf_ptr) < 32768)
      return AVERROR(EAGAIN);
  }
  while (true) {
    int err = av_read_frame(input.get(), packet.get());
    if (err == AVERROR_EOF && bytes.push && !bytes.closed)
      return AVERROR(EAGAIN);
    if (err < 0 || packet->stream_index == index)
      return err;
    av_packet_unref(packet.get());
  }
}
Buffer AvfDecoder::transform() {
  auto *a = decoded.get();
  if (locate) {
    auto *s = input->streams[index];
    int64_t pts = a->best_effort_timestamp;
    require(pts != AV_NOPTS_VALUE, "seek needs timestamps", AVF_ERROR_DECODE);
    auto base = s->start_time == AV_NOPTS_VALUE ? 0 : s->start_time;
    require((base <= 0 || pts >= INT64_MIN + base) &&
                (base >= 0 || pts <= INT64_MAX + base),
            "timestamp overflow");
    position = av_rescale_q(pts - base, s->time_base, {1, a->sample_rate});
    locate = false;
  }
  auto v = view_of(*a);
  bool changed = source.channels && !same(source, v.format);
  if (!changed) {
    source = v.format;
    if (!same(source, resolve(source, options.output)))
      return converter.process(v);
  }
  auto owned = frame();
  av_frame_move_ref(owned.get(), a);
  auto result = wrap(std::move(owned));
  if (changed) {
    pending = std::move(result);
    return {};
  }
  return result;
}
int AvfDecoder::read(Buffer &out) {
  out.reset();
  if (remainder) {
    out = std::move(remainder);
    position += out->view.frames;
    return AVF_OK;
  }
  if (!decoder) {
    require(bytes.push && !input, "decoder initialization failed",
            AVF_ERROR_INVALID_STATE);
    if (bytes.closed && !bytes.available())
      return AVF_EOF;
    if (!bytes.closed && bytes.available() < 32768)
      return AVF_NEED_INPUT;
    open(nullptr);
  }
  for (;;) {
    if (state == State::Done)
      return AVF_EOF;
    if (pending || state == State::DrainConverter) {
      out = converter.finish();
      if (!out) {
        if (!pending) {
          state = State::Done;
          return AVF_EOF;
        }
        converter = AvfConverter(options.output);
        source = pending->view.format;
        auto v = pending->view;
        if (same(source, resolve(source, options.output)))
          out = std::move(pending);
        else {
          out = converter.process(v);
          pending.reset();
        }
      }
    } else {
      int err = avcodec_receive_frame(decoder.get(), decoded.get());
      if (err == AVERROR_EOF) {
        state = State::DrainConverter;
        continue;
      }
      if (err == AVERROR(EAGAIN)) {
        require(state == State::Reading, "decoder stalled while draining",
                AVF_ERROR_DECODE);
        if (!packet->size) {
          err = next_packet();
          if (err == AVERROR(EAGAIN))
            return AVF_NEED_INPUT;
          if (err == AVERROR_EOF) {
            check(avcodec_send_packet(decoder.get(), nullptr), "drain decoder",
                  AVF_ERROR_DECODE);
            state = State::DrainCodec;
            continue;
          }
          check(err, "read packet");
        }
        err = avcodec_send_packet(decoder.get(), packet.get());
        if (err == AVERROR(EAGAIN))
          continue;
        av_packet_unref(packet.get());
        check(err, "submit packet", AVF_ERROR_DECODE);
        continue;
      }
      check(err, "receive audio", AVF_ERROR_DECODE);
      out = transform();
    }
    if (!out || !out->view.frames) {
      out.reset();
      continue;
    }
    auto &v = out->view;
    int64_t begin = samples(start, v.format.sample_rate);
    require(position <= INT64_MAX - v.frames, "position overflow");
    auto first = position;
    position += v.frames;
    if (position <= begin) {
      out.reset();
      continue;
    }
    if (first < begin)
      v = slice(v, begin - first, position - begin);
    return AVF_OK;
  }
}
void AvfDecoder::seek(double t) {
  require(input && !bytes.push && input->pb &&
              (input->pb->seekable & AVIO_SEEKABLE_NORMAL),
          "input cannot seek", AVF_ERROR_INVALID_STATE);
  auto *s = input->streams[index];
  int rate = decoder->sample_rate;
  samples(t, options.output.sample_rate ? options.output.sample_rate : rate);
  // Start lossy codecs early to restore their prediction state. For a
  // different output rate replay the prefix so the filter phase is exact.
  bool pcm = av_get_exact_bits_per_sample(decoder->codec_id) > 0;
  double target = pcm ? t : std::max(0.0, t - 0.5);
  bool fast =
      target > 0 && rate > 0 &&
      (!options.output.sample_rate || options.output.sample_rate == rate);
  int64_t base = s->start_time == AV_NOPTS_VALUE ? 0 : s->start_time;
  int64_t offset =
      fast ? av_rescale_q(samples(target, rate), {1, rate}, s->time_base) : 0;
  require(offset >= 0 && (base <= 0 || offset <= INT64_MAX - base),
          "seek overflow");
  int err =
      av_seek_frame(input.get(), index, base + offset, AVSEEK_FLAG_BACKWARD);
  if (err < 0 && fast) {
    fast = false;
    err = av_seek_frame(input.get(), index, base, AVSEEK_FLAG_BACKWARD);
  }
  check(err, "seek");
  avcodec_flush_buffers(decoder.get());
  av_packet_unref(packet.get());
  av_frame_unref(decoded.get());
  converter = AvfConverter(options.output);
  pending.reset();
  remainder.reset();
  source = {};
  position = 0;
  start = t;
  locate = fast;
  state = State::Reading;
}
Buffer AvfDecoder::read_all(double stop) {
  require(!bytes.push && input, "read_all needs an opened offline input",
          AVF_ERROR_INVALID_STATE);
  require(std::isfinite(stop) && (!stop || stop > start), "invalid stop");
  auto result = std::make_unique<AvfAudioBuffer>();
  Buffer b;
  while (true) {
    int status = read(b);
    if (status == AVF_EOF)
      break;
    require(status == AVF_OK, "input blocked", AVF_ERROR_IO);
    auto v = b->view;
    if (stop) {
      auto end = samples(stop, v.format.sample_rate);
      if (position >= end) {
        auto count = std::max<int64_t>(0, end - (position - v.frames));
        result->append(slice(v, 0, count));
        if (count < v.frames) {
          b->view = slice(v, count, v.frames - count);
          position -= b->view.frames;
          remainder = std::move(b);
        }
        break;
      }
    }
    result->append(v);
  }
  return result;
}

#include "buffer.h"
namespace avf {
thread_local AvfAudioStats stats{};
static constexpr AVSampleFormat formats[] = {
    AV_SAMPLE_FMT_NONE, AV_SAMPLE_FMT_U8,  AV_SAMPLE_FMT_S16, AV_SAMPLE_FMT_S32,
    AV_SAMPLE_FMT_FLT,  AV_SAMPLE_FMT_DBL, AV_SAMPLE_FMT_S64};
AVSampleFormat sample_format(AvfAudioFormat f) {
  require(f.dtype >= AVF_SAMPLE_FMT_U8 && f.dtype <= AVF_SAMPLE_FMT_S64,
          "unknown dtype");
  require(f.layout == AVF_LAYOUT_PLANAR || f.layout == AVF_LAYOUT_INTERLEAVED,
          "invalid sample layout");
  return f.layout == AVF_LAYOUT_PLANAR
             ? av_get_planar_sample_fmt(formats[f.dtype])
             : formats[f.dtype];
}
static void validate_format(AvfAudioFormat f) {
  sample_format(f);
  require(f.sample_rate > 0 && f.channels > 0 && f.channels <= AVF_MAX_CHANNELS,
          "invalid sample rate or channels");
  if (f.channel_mask)
    require(av_popcount64(f.channel_mask) == f.channels,
            "channel mask does not match count");
}
void layout(AVChannelLayout &l, AvfAudioFormat f) {
  validate_format(f);
  if (f.channel_mask)
    check(av_channel_layout_from_mask(&l, f.channel_mask), "channel layout");
  else {
    l.order = AV_CHANNEL_ORDER_UNSPEC;
    l.nb_channels = f.channels;
  }
}
AvfAudioFormat describe(const AVFrame &a) {
  auto fmt = static_cast<AVSampleFormat>(a.format);
  auto it = std::find(std::begin(formats) + 1, std::end(formats),
                      av_get_packed_sample_fmt(fmt));
  require(it != std::end(formats), "unsupported sample format",
          AVF_ERROR_UNSUPPORTED);
  auto &l = a.ch_layout;
  require(l.order == AV_CHANNEL_ORDER_NATIVE ||
              l.order == AV_CHANNEL_ORDER_UNSPEC,
          "custom channel order unsupported", AVF_ERROR_UNSUPPORTED);
  AvfAudioFormat f{int(it - formats),
                   av_sample_fmt_is_planar(fmt) ? AVF_LAYOUT_PLANAR
                                                : AVF_LAYOUT_INTERLEAVED,
                   a.sample_rate, l.nb_channels,
                   l.order == AV_CHANNEL_ORDER_NATIVE ? l.u.mask : 0};
  validate_format(f);
  return f;
}
AvfAudioFormat resolve(AvfAudioFormat in, AvfAudioFormat out) {
  if (!out.dtype)
    out.dtype = in.dtype;
  if (out.layout == AVF_LAYOUT_AUTO)
    out.layout = in.layout;
  if (!out.sample_rate)
    out.sample_rate = in.sample_rate;
  if (!out.channels)
    out.channels =
        out.channel_mask ? av_popcount64(out.channel_mask) : in.channels;
  if (!out.channel_mask) {
    if (out.channels == in.channels)
      out.channel_mask = in.channel_mask;
    else if (out.channels > 0 && out.channels <= AVF_MAX_CHANNELS) {
      AVChannelLayout l{};
      av_channel_layout_default(&l, out.channels);
      if (l.order == AV_CHANNEL_ORDER_NATIVE)
        out.channel_mask = l.u.mask;
      av_channel_layout_uninit(&l);
    }
  }
  validate_format(out);
  return out;
}
bool same(AvfAudioFormat a, AvfAudioFormat b) {
  return a.dtype == b.dtype && a.layout == b.layout &&
         a.sample_rate == b.sample_rate && a.channels == b.channels &&
         a.channel_mask == b.channel_mask;
}
static size_t bytes(AvfAudioFormat f, int64_t n) {
  size_t stride = av_get_bytes_per_sample(sample_format(f)) *
                  (f.layout == AVF_LAYOUT_PLANAR ? 1 : f.channels);
  require(n >= 0 && uint64_t(n) <= PTRDIFF_MAX / stride,
          "audio byte length overflow");
  return stride * n;
}
void validate(const AvfAudioView &v) {
  validate_format(v.format);
  auto size = bytes(v.format, v.frames);
  for (int i = 0; i < planes(v.format); ++i)
    require(!size || (v.planes[i] && v.plane_bytes[i] >= size),
            "missing or short audio plane");
}
AvfAudioView slice(const AvfAudioView &v, int64_t offset, int64_t count) {
  require(offset >= 0 && count >= 0 && offset <= v.frames &&
              count <= v.frames - offset,
          "invalid audio range");
  auto result = v;
  result.frames = count;
  for (int i = 0; i < planes(v.format); ++i) {
    if (offset)
      result.planes[i] += bytes(v.format, offset);
    result.plane_bytes[i] = bytes(v.format, count);
  }
  return result;
}
Frame allocate_frame(AvfAudioFormat f, int count) {
  auto a = frame();
  layout(a->ch_layout, f);
  a->sample_rate = f.sample_rate;
  a->format = sample_format(f);
  a->nb_samples = count;
  if (count)
    check(av_frame_get_buffer(a.get(), 0), "allocate audio frame");
  return a;
}
AvfAudioView view_of(const AVFrame &a) {
  AvfAudioView v{};
  v.format = describe(a);
  v.frames = a.nb_samples;
  for (int i = 0; i < planes(v.format); ++i) {
    v.planes[i] = v.frames ? a.extended_data[i] : nullptr;
    v.plane_bytes[i] = bytes(v.format, v.frames);
  }
  return v;
}
Buffer wrap(Frame a) {
  auto b = std::make_unique<AvfAudioBuffer>();
  b->view = view_of(*a);
  b->owner = std::move(a);
  return b;
}
Buffer copy(const AvfAudioView &v) {
  auto b = std::make_unique<AvfAudioBuffer>();
  b->append(v);
  return b;
}
} // namespace avf
void AvfAudioBuffer::append(const AvfAudioView &v) {
  using namespace avf;
  if (storage.empty()) {
    view.format = v.format;
    storage.resize(planes(v.format));
  }
  require(same(view.format, v.format), "format changed during aggregation",
          AVF_ERROR_UNSUPPORTED);
  require(v.frames <= INT64_MAX - view.frames, "audio too long");
  for (int i = 0; i < planes(v.format); ++i) {
    auto size = bytes(v.format, v.frames);
    if (size)
      storage[i].insert(storage[i].end(), v.planes[i], v.planes[i] + size);
    stats.pcm_bytes_copied += size;
    view.planes[i] = storage[i].data();
    view.plane_bytes[i] = storage[i].size();
  }
  view.frames += v.frames;
}

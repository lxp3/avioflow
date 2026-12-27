#include "converter.h"
using namespace avf;
Buffer AvfConverter::process(const AvfAudioView &v) {
  require(!finished, "converter already finished", AVF_ERROR_INVALID_STATE);
  validate(v);
  if (!source.channels) {
    output = resolve(v.format, target);
    if (!same(v.format, output)) {
      AVChannelLayout from{}, to{};
      layout(from, v.format);
      layout(to, output);
      SwrContext *raw = nullptr;
      check(swr_alloc_set_opts2(
                &raw, &to, sample_format(output), output.sample_rate, &from,
                sample_format(v.format), v.format.sample_rate, 0, nullptr),
            "create converter");
      context.reset(raw);
      check(swr_init(raw), "initialize converter", AVF_ERROR_UNSUPPORTED);
    }
    source = v.format;
  }
  require(same(source, v.format), "converter input changed");
  if (!context)
    return copy(v);
  if (!v.frames)
    return wrap(allocate_frame(output, 0));
  return convert(v.planes, narrow(v.frames));
}
Buffer AvfConverter::convert(const uint8_t *const *data, int count) {
  int capacity = swr_get_out_samples(context.get(), count);
  check(capacity, "estimate converter capacity");
  auto out = allocate_frame(output, std::max(1, capacity));
  ++stats.conversion_calls;
  int n = swr_convert(context.get(), out->extended_data, out->nb_samples, data,
                      count);
  check(n, "convert audio");
  out->nb_samples = n;
  return wrap(std::move(out));
}
Buffer AvfConverter::finish() {
  if (finished || !context) {
    finished = true;
    return {};
  }
  auto b = convert(nullptr, 0);
  if (b->view.frames)
    return b;
  finished = true;
  return {};
}

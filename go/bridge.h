#pragma once
// Copy the thread-local error before returning from cgo.
#include <avioflow/c_api.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  int code, native;
  char *message;
} Result;
static Result result(int code) {
  Result r = {code};
  if (code < 0) {
    r.native = avf_last_native_error();
    const char *message = avf_last_error();
    size_t size = strlen(message) + 1;
    r.message = malloc(size);
    if (r.message)
      memcpy(r.message, message, size);
  }
  return r;
}
static Result openDecoder(const char *path, const uint8_t *data, size_t n,
                          int stream, AvfDecodeOptions *o, AvfDecoder **out) {
  if (stream)
    return result(avf_decoder_stream(o, out));
  if (path)
    return result(avf_decoder_open(path, o, out));
  return result(avf_decoder_memory(data, n, 0, o, out));
}
static Result readAudio(AvfDecoder *d, int all, double stop,
                        AvfAudioBuffer **out) {
  return result(all ? avf_decoder_read_all(d, stop, out)
                    : avf_decoder_read(d, out));
}
static Result feed(AvfDecoder *d, const uint8_t *p, size_t n) {
  return result(avf_decoder_feed(d, p, n));
}
static Result finishInput(AvfDecoder *d) {
  return result(avf_decoder_finish_input(d));
}
static Result seek(AvfDecoder *d, double t) {
  return result(avf_decoder_seek(d, t));
}
static Result info(AvfDecoder *d, const char *path, AvfMediaInfo **out) {
  return result(d ? avf_decoder_info(d, out) : avf_probe(path, out));
}
static Result openEncoder(const char *path, AvfEncodeOptions *o,
                          AvfEncoder **out) {
  return result(avf_encoder_open(path, o, out));
}
static Result finish(AvfEncoder *e) { return result(avf_encoder_finish(e)); }
static Result converter(AvfAudioFormat f, AvfConverter **out) {
  return result(avf_converter_new(f, out));
}
static Result flush(AvfConverter *c, AvfAudioBuffer **out) {
  return result(avf_converter_finish(c, out));
}
static Result process(AvfEncoder *e, AvfConverter *c, AvfAudioFormat f,
                      int64_t frames, const uint8_t *data, size_t n,
                      AvfAudioFormat target, AvfAudioBuffer **out) {
  AvfAudioView v = {f, frames, {data}, {n}};
  if (e)
    return result(avf_encoder_write(e, &v));
  return result(c ? avf_converter_process(c, &v, out)
                  : avf_convert_audio(&v, target, out));
}

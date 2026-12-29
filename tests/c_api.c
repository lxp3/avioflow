#include <avioflow/c_api.h>
#include <stdio.h>
#define CHECK(expr)                                                            \
  do {                                                                         \
    if (!(expr)) {                                                             \
      fprintf(stderr, "line %d: %s\n", __LINE__, avf_last_error());            \
      return 1;                                                                \
    }                                                                          \
  } while (0)
int main(int argc, char **argv) {
  char path[2048];
  CHECK(argc == 2);
  snprintf(path, sizeof(path), "%s/zh-s16.wav", argv[1]);
  AvfDecoder *d = NULL;
  AvfDecodeOptions options = AVF_DECODE_OPTIONS_INIT;
  CHECK(avf_decoder_open(path, &options, &d) == AVF_OK);
  AvfAudioBuffer *b = NULL;
  CHECK(avf_decoder_read(d, &b) == AVF_OK);
  avf_decoder_free(d);
  const AvfAudioView *v = avf_audio_view(b);
  CHECK(v && v->frames && v->format.dtype == AVF_SAMPLE_FMT_S16);
  CHECK(v->format.layout == AVF_LAYOUT_INTERLEAVED);
  AvfEncoder *e = NULL;
  AvfEncodeOptions params = AVF_ENCODE_OPTIONS_INIT;
  CHECK(params.compression_level == -1);
  AvfCodecOption invalid = {"unknown", "1"};
  params.codec_options = &invalid;
  params.codec_option_count = 1;
  CHECK(avf_encoder_open(NULL, &params, &e) == AVF_ERROR_INVALID_ARGUMENT && !e);
  CHECK(avf_encoder_open(NULL, NULL, &e) == AVF_OK);
  CHECK(avf_encoder_write(e, v) == AVF_OK);
  avf_audio_free(b);
  CHECK(avf_encoder_finish(e) == AVF_OK);
  size_t n = 0;
  CHECK(avf_encoder_bytes(e, &n) && n > 44);
  avf_encoder_free(e);
  CHECK(avf_decoder_read(NULL, &b) == AVF_ERROR_INVALID_ARGUMENT && !b);
  CHECK(avf_last_error()[0]);
  AvfCaptureOptions capture_options = AVF_CAPTURE_OPTIONS_INIT;
  AvfCapture *capture = NULL;
  CHECK(capture_options.output.sample_rate == 16000);
  capture_options.frame_ms = 0;
  CHECK(avf_capture_open(&capture_options, &capture) ==
            AVF_ERROR_INVALID_ARGUMENT &&
        !capture);
#if defined(__linux__)
  CHECK(avf_capture_open(NULL, &capture) == AVF_ERROR_UNSUPPORTED && !capture);
#endif
  return 0;
}

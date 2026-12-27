#include <avioflow/avioflow.hpp>
#include <cstring>
#include <iostream>
using namespace avioflow;
int main(int argc, char **) try {
  bool supported = false;
  avf_capabilities(
      AVF_MUXERS,
      [](const char *name, const char *, void *flag) {
        if (!std::strcmp(name, "mp4"))
          *static_cast<bool *>(flag) = true;
      },
      &supported);
  if (!supported) {
    std::cout << "SKIP: no mp4 muxer\n";
    return 0;
  }
  if (argc == 1)
    return 0;
  TrackOptions o;
  o.overwrite = 1;
  extract_audio("video.mp4", "track.m4a", o);
  replace_audio("video.mp4", "track.m4a", "replace.mp4", o);
  append_audio("video.mp4", "track.m4a", "append.mkv", o);
  if (probe("append.mkv").size() != 3)
    return 2;
  o.stream_index = 2;
  extract_audio("append.mkv", "second.m4a", o);
  o = TrackOptions();
  o.overwrite = 1;
  o.codec = "pcm_s16le";
  o.output.sample_rate = 16000;
  extract_audio("video.mp4", "pcm.wav", o);
  if (load_audio("pcm.wav").format().sample_rate != 16000)
    return 3;
  EncodeOptions enc;
  enc.overwrite = true;
  transcode_audio("pcm.wav", "transcoded.flac", enc);
  if (load_audio("transcoded.flac").sample_rate() != 16000)
    return 9;
  o.codec = "aac";
  replace_audio("video.mp4", "pcm.wav", "encoded.mp4", o);
  if (probe("encoded.mp4").size() != 2)
    return 4;
  o = TrackOptions();
  o.overwrite = 1;
  try {
    extract_audio("track.m4a", "incompatible.mp3", o);
    return 5;
  } catch (const Error &) {
  }
  o.stream_index = 0;
  try {
    extract_audio("video.mp4", "invalid.m4a", o);
    return 8;
  } catch (const Error &) {
  }
  try {
    replace_audio("video.mp4", "track.m4a", "replace.mp4");
    return 6;
  } catch (const Error &) {
  }
  try {
    extract_audio("track.m4a", "track.m4a", o);
    return 7;
  } catch (const Error &) {
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

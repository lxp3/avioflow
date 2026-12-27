#include <avioflow/avioflow.hpp>
int main(int argc, char **argv) {
  if (argc != 2)
    return 1;
  std::string file = std::string(argv[1]) + "/zh.wav";
  auto audio = avioflow::load_audio<int16_t>(file, 16000, 1);
  auto e = avioflow::AudioEncoder::memory();
  e.write(audio);
  e.finish();
  auto bytes = e.bytes();
  return avioflow::AudioDecoder::memory(bytes.data(), bytes.size())
             .read_all()
             .frames() != audio.frames();
}

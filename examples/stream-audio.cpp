#include <avioflow/avioflow.hpp>
#include <iostream>
int main(int argc, char **argv) try {
  if (argc != 3) {
    std::cerr << "stream-audio INPUT OUTPUT.wav\n";
    return 2;
  }
  avioflow::AudioDecoder decoder(
      argv[1], avioflow::AudioFormat::interleaved<int16_t>(16000, 1));
  avioflow::AudioEncoder encoder(argv[2]);
  while (auto block = decoder.read())
    encoder.write(block);
  encoder.finish();
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

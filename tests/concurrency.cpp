#include <avioflow/avioflow.hpp>
#include <future>
#include <iostream>

int main(int argc, char **argv) try {
  if (argc != 2)
    return 1;
  const std::string path = std::string(argv[1]) + "/zh-s16.wav";
  std::promise<void> ready, resume;
  auto start = ready.get_future();
  auto finish = resume.get_future();
  auto worker = std::async(std::launch::async, [&] {
    AvfDecoder *d = nullptr;
    const auto status = avf_decoder_open(nullptr, nullptr, &d);
    const std::string message = avf_last_error();
    ready.set_value();
    finish.wait();
    if (status != AVF_ERROR_INVALID_ARGUMENT || message.empty() ||
        message != avf_last_error() || avf_audio_stats().buffers_created)
      throw std::runtime_error("shared error or stats state");
    return avioflow::load_audio(path).frames();
  });
  start.wait();
  avioflow::AudioBuffer block;
  try {
    block = avioflow::load_audio(path);
  } catch (...) {
    resume.set_value();
    throw;
  }
  const auto created = avf_audio_stats().buffers_created;
  resume.set_value();
  return created && worker.get() == block.frames() ? 0 : 1;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

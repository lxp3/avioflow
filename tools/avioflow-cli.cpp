#include <avioflow/avioflow.hpp>
#include <iostream>
using namespace avioflow;
int main(int argc, char **argv) try {
  std::string op = argc > 1 ? argv[1] : "";
  TrackOptions options;
  if (op == "probe" && argc == 3) {
    auto m = probe(argv[2]);
    std::cout << m.container() << " " << m.duration() << "s\n";
    for (size_t i = 0; i < m.size(); i++) {
      auto &s = m.stream(i);
      std::cout << s.index << " " << s.media_type << " " << s.codec << " "
                << s.language << " " << s.sample_rate << " Hz " << s.channels
                << " ch\n";
    }
  } else if (op == "extract" && (argc == 4 || argc == 5)) {
    if (argc == 5)
      options.codec = argv[4];
    extract_audio(argv[2], argv[3], options);
  } else if ((op == "append" || op == "replace") && (argc == 5 || argc == 6)) {
    if (argc == 6)
      options.codec = argv[5];
    if (op == "append")
      append_audio(argv[2], argv[3], argv[4], options);
    else
      replace_audio(argv[2], argv[3], argv[4], options);
  } else {
    std::cerr << "avioflow-cli probe INPUT\n"
                 "avioflow-cli extract INPUT OUTPUT [CODEC]\n"
                 "avioflow-cli replace|append VIDEO AUDIO OUTPUT [CODEC]\n";
    return 2;
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

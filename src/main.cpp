// main: argument parsing and application startup.

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "music.hpp"
#include "tui.hpp"

namespace {

void printUsage(const char* argv0) {
  std::fprintf(stderr,
               "Usage: %s [--seed <number>] [--mute]\n"
               "  --seed <number>  Deterministic run seed\n"
               "  --mute           Start with audio muted\n",
               argv0);
}

}  // namespace

int main(int argc, char** argv) {
  std::setlocale(LC_ALL, "");  // UTF-8 terminal output through ncursesw
  notehand::AppOptions opts;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--seed") == 0) {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "--seed requires a numeric value\n");
        printUsage(argv[0]);
        return 1;
      }
      char* end = nullptr;
      opts.seed = std::strtoull(argv[++i], &end, 10);
      if (end == nullptr || *end != '\0') {
        std::fprintf(stderr, "Invalid seed: %s\n", argv[i]);
        printUsage(argv[0]);
        return 1;
      }
      opts.seedProvided = true;
    } else if (std::strcmp(argv[i], "--mute") == 0) {
      opts.mute = true;
    } else {
      std::fprintf(stderr, "Unknown argument: %s\n", argv[i]);
      printUsage(argv[0]);
      return 1;
    }
  }
  return notehand::runApp(opts);
}

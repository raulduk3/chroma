#pragma once

// tui: ncurses rendering and input. Owns the application loop.

#include <cstdint>

namespace notehand {

struct AppOptions {
  std::uint64_t seed = 0;
  bool seedProvided = false;
  bool mute = false;
};

int runApp(const AppOptions& opts);

}  // namespace notehand

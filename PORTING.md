# Porting CHROMA

The portability boundary is [core] versus [presentation]. `music`,
`content`, `theme`, and `game` remain platform-free C++: no ncurses, audio,
or OS headers. `tui` and `audio` are the terminal presentation and may be
thrown away.

A Unity or Godot port keeps `chroma_core` as a C++ library, or transliterates
its rules faithfully into the destination language. It rewrites rendering,
input, and the procedural audio synth as scenes and engine services. The
game logic, scoring, content, and disguise rules stay the source of truth.

Any core change that preserves this boundary costs nothing now and saves the
port later. Keep the core pure so ASCII can finish proving the design before
art or platform work begins.

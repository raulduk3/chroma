# CHROMA — agent contract

Terminal roguelike deckbuilder (C++20, ncursesw, miniaudio). The player
builds color "Blends" on a machine; secretly it is music theory. THE
DISGUISE IS THE PRODUCT — read Invariants before touching any string.

## Build & verify
cmake -S . -B build && cmake --build build # binary: build/chroma
ctest --test-dir build --output-on-failure # must stay green
Windows Terminal: powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap-windows.ps1 -Build
then .\scripts\run-windows.ps1 --mute --seed 7
Headless smoke (no real terminal needed):
 tmux new-session -d -s c -x 110 -y 32 'env LC_ALL=en_US.UTF-8 TERM=xterm-256color ./build/chroma --mute --seed 7'
 tmux send-keys -t c Down Enter; sleep 1; tmux capture-pane -t c -p; tmux kill-server
Min terminal 100x30. Always use --seed when reproducing anything.

## Architecture — the portability line
src/music.* recognition + scoring engine. PURE. [core]
src/content.* ALL balance numbers, families, targets, shop. [core]
src/theme.* fiction: colors, sizes, hue mixing, wheel. [core]
src/game.* run state, deck flow, placement, shop, RNG. [core]
src/tui.* every screen, ~5k lines ncurses. [presentation]
src/audio.* procedural synth + playback. [presentation]
tests/ assert suite over [core] only.
[core] is the future Unity/Godot library: it must never include ncurses,
audio, or OS headers. New MECHANICS go in core with tests; new DISPLAY
goes in tui. If a change needs both, core first, tests, then tui.

## Invariants — breaking one is a bug even if tests pass
- Disguise: player-visible strings never use music words (note letters,
 chord, octave, tempo, melody...). The ONE sanctioned leak is the dim
 "♪ ..." footnote layer, one small clue per surface.
- The wheel IS chromatic ROYGBIV: naturals spell the rainbow, sharps are
 the in-between shades, touching = semitone smear, spaced = ring. Mix hue
 is paint-like; mix vividness comes from true interval consonance
 (mixHue). Never reorder.
- Rank ladder: SPARK 5 < PAIR 5 < TWINS/RING/MIRROR 10 < TRIO 15 <
 QUAD 20 < QUINT 25 < HEX 30 < SEPT 35 (+5 pts +1 mult per level).
- The Order is a floor, never the win: targets in content.cpp are tuned so
 following the Order barely clears. A1 Small = exactly (15+5)x2 = 40.
- Tutorial promise: applyTutorialTuning pins guided-ante targets (40/80/160)
 to what the Order exactly yields. If you touch scoring or targets,
 re-derive these three numbers and update them.
- State is shown as UI, not words: glyphs/color/bars (▸n ▲ + ◆, glow
 labels, banked/staged score bar). Don't add text state markers.
- Tests pin internal names (noteName, chordRecipe). Display always goes
 through theme.* (colorName, crystalName, colorRecipe, musicalName).

## Workflow
- Branch: feat/<slug> | fix/<slug> | tune/<slug>. Squash-merge to main,
 delete branch. main is always playable.
- VERSION GATE (top policy): every accepted commit advances VERSION. Features
  advance MINOR; fixes, tuning, docs, and build changes advance PATCH. Update
  the matching CHANGELOG heading; tag each playable main commit vX.Y.Z. Keep
  branch work amendable until its one versioned squash commit is ready.
- Definition of done: build clean · ctest green · tmux smoke of the screen
 you touched · one CHANGELOG line under Unreleased · no disguise leaks ·
 invariant changes mirrored here and in DESIGN.md.
- tune/ branches change numbers only; commit body must show the math
 (what clears what, exactly).
- Keep diffs small. One concern per branch. Comment only what code can't
 say (constraints, math, why).

## Horizon
Prove the game in ASCII. Mature it fully here. Then port: [core] compiles
into Unity/Godot as a library; tui/audio get rewritten as scenes. Never
spend effort making presentation portable — spend it keeping core pure.

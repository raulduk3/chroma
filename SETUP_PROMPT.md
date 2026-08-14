# Prompt: professionalize the CHROMA repository

> Run this prompt with Claude Code from `~/Dev/games/chroma`. It sets up a
> private, closed-source-style repo with a minimal internal dev lifecycle,
> built for AI-driven development. Execute every step; ask nothing unless a
> step would destroy data.

---

You are setting up version control and a development lifecycle for CHROMA,
a working C++20 + ncursesw terminal roguelike deckbuilder. This is a
**private, internal project** run like a closed-source game studio of one
human plus AI agents. No open-source ceremony: no license file, no
CONTRIBUTING.md, no issue templates, no CI service. Simple, internal,
disciplined.

Strategy context you must preserve in the docs you write: the game is being
**proven in ASCII first** — art, engine ports, and platforms come only after
the design matures. One day it moves to Unity or Godot, so the engine core
must stay portable. The repo's job is to keep the game always playable,
changes small and reviewable, and every rule an agent needs in one small
file.

## 1. Git

- `git init` on the current directory. Default branch `main`.
- Write `.gitignore`: `build/`, `.DS_Store`, `*.o`, `.cache/`, `compile_commands.json`.
- Do NOT create or push to any remote. When a remote is added later it will
  be a **private** GitHub repo; note this in the README's final section in
  one sentence.
- Initial commit: the entire tree, message `chroma v0.1.0 — playable ASCII proof`.
  Tag it `v0.1.0`.

## 2. Lifecycle (keep it this simple, write it into CLAUDE.md)

- `main` is **always playable**. Nothing merges that fails the Definition
  of Done.
- Work happens on short-lived branches: `feat/<slug>` (new mechanics or UI),
  `fix/<slug>` (bugs), `tune/<slug>` (balance-number-only changes).
  Squash-merge to `main`, delete the branch.
- Tag playable milestones `v0.MINOR.PATCH` (minor = feature milestone,
  patch = fixes/tuning). No release builds, no artifacts — a tag is enough.
- `CHANGELOG.md` with an `## Unreleased` section at top; every merge adds
  one line under it; tagging moves the section under the version heading.

## 3. Files to create

Create these five files. Keep every one short — they are loaded into agent
context constantly, so every sentence must earn its tokens.

### `CLAUDE.md` (the agent contract — write exactly this content)

```markdown
# CHROMA — agent contract

Terminal roguelike deckbuilder (C++20, ncursesw, miniaudio). The player
builds color "Blends" on a machine; secretly it is music theory. THE
DISGUISE IS THE PRODUCT — read Invariants before touching any string.

## Build & verify
cmake -S . -B build && cmake --build build      # binary: build/chroma
ctest --test-dir build --output-on-failure      # must stay green
Headless smoke (no real terminal needed):
  tmux new-session -d -s c -x 110 -y 32 'env LC_ALL=en_US.UTF-8 TERM=xterm-256color ./build/chroma --mute --seed 7'
  tmux send-keys -t c Down Enter; sleep 1; tmux capture-pane -t c -p; tmux kill-server
Min terminal 100x30. Always use --seed when reproducing anything.

## Architecture — the portability line
src/music.*    recognition + scoring engine. PURE.            [core]
src/content.*  ALL balance numbers, families, targets, shop.  [core]
src/theme.*    fiction: colors, sizes, hue mixing, wheel.     [core]
src/game.*     run state, deck flow, placement, shop, RNG.    [core]
src/tui.*      every screen, ~5k lines ncurses.               [presentation]
src/audio.*    procedural synth + playback.                   [presentation]
tests/         assert suite over [core] only.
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
```

### `DESIGN.md`

One page, restating what the game IS so agents don't re-derive it: the
disguise concept (colors=pitch classes in chromatic ROYGBIV order, sizes=octaves
inverted, Blends=chords, Orders=progressions), the target curve
(learn 40/90/240 · play 160/240/360 · scale 400/600/900) with the exact
Order math, the three endless endgame builds (Pattern Levels, stacked
Dynamos, Polish), and the teaching ladder (13 puzzle lessons → guided ante
40/80/160 → real run). Pull precise wording from README.md; do not
duplicate the README — DESIGN.md states rules and math, README sells the
game.

### `ROADMAP.md`

Three phases, a few bullets each, present tense, no dates:
1. **Prove (now)**: ASCII only — tutorial feel, balance, hover/teach layer,
   playtests with humans.
2. **Mature**: content breadth (more Orders, Modules, Charms, bosses,
   endless mode), difficulty options, save/resume, accessibility
   (8-color fallback, no-audio play).
3. **Port**: Unity or Godot decision, core compiled as library, art
   direction from the glow/rainbow language already proven in ASCII.

### `PORTING.md`

Half a page: the [core]/[presentation] boundary, what a port keeps
(chroma_core as C++ lib or transliterated), what it rewrites (rendering,
input, audio synth), and the rule that any core change keeping this
possible costs nothing now but saves the port.

### `CHANGELOG.md`

`## Unreleased` (empty) then `## v0.1.0` with one line: initial playable
ASCII proof: full disguise layer, hue mixing, puzzle tutorial, guided ante,
3-ante run with on-ramp and scaling endgame.

## 4. Finish

- Add a short "Development" section to README.md: point to CLAUDE.md for
  the agent contract, name the branch prefixes, state "private repo — do
  not publish" in one line.
- Commit everything as `docs: repo lifecycle and agent contract`, then
  show `git log --oneline` and the file list as proof.
```

# CHROMA

A crystal-craft roguelike deckbuilder for the terminal. You draw exact
Crystals — each one a **Color** and a **Size** — and socket them into a
machine's **Rack**: horizontal position is firing order, vertical stacking
fuses crystals into **Blends**. At the end of each Blind the finished Rack is
ignited and scored once as one piece: `SCORE = POINTS x MULT`. Base values
are deliberately compressed and all base Mult is 1 — the huge numbers come
from Pattern Levels, Charms, Modules, size spread, and deck construction:
the run build, not raw recipe knowledge.

The core loop:

```
Draw Crystals -> Socket 1-5 per Turn -> Test -> Ignite -> Score
```

Everything hums: crystals sound when touched, Blends glow as one voice, and
your winning Rack loops with the workshop groove underneath. All audio is
generated procedurally through miniaudio; the game is fully playable muted.

## The wheel

The twelve Colors sit on a wheel — and you already know the order:

```
Red (Rust) Orange (Amber) Yellow Green (Teal) Blue (Azure) Indigo (Plum) Violet
```

ROYGBIV, with five in-between shades in parentheses. Two spots have no
in-between — Yellow→Green and Violet→Red — and that irregularity is
load-bearing (♪ it is the scale's own half steps). Three rules carry the
whole game:

- **Touching colors smear.** Force Red against Rust — the shade between —
  and they crowd each other: a sour, murky curdle that *costs* points.
- **Spaced colors ring.** Red + Blue lock as one strong voice (a RING).
  Red + Yellow + Blue — the three primaries — snap into the Bright Trio.
- **Shapes slide.** A Blend recipe is a *shape* on the wheel — slide it to
  any base Color and it still works. The Blend Book (`H`) rotates every
  recipe live.

And colors genuinely **mix**: every occupied socket fills its glow strip
with the actual blended hue of its crystals (the circular mean on the
wheel), so the finished Rack reads as a sequence of light. Tight shapes mix
vivid; spread shapes mix soft; torn shapes mix murky grey — the same
judgment the score makes, rendered as color. Blends of 4+ Colors carry a
dot texture so rich recipes read differently from simple ones. Press `W`
for the **Hue Wheel**: browse every blend family, turn its base around the
ring, and watch the center swatch show the exact hue it makes — plus the
current Order rendered as the light sequence it will become.

Sizes work like bells: **Huge crystals hum deep, Small crystals hum keen.**
Two sizes of one Color are a Mirror. Spreading a Blend across sizes pays a
span bonus.

## The ladder

Hands rank like poker, and the names count for you:

```
SPARK 5 < PAIR 5 < TWINS / RING / MIRROR 10 < TRIO 15 < QUAD 20 < QUINT 25 < HEX 30 < SEPT 35
```

Every socket announces its current hand on its glow bar ("TRIO 15", with a
✕ count for crystals contributing nothing), and every crystal you stage
gets an instant verdict under the Rack: green when you made or grew a hand
("RING → Red BRIGHT TRIO 10 → 15 pts"), red when it added nothing, curdled,
or broke a filled Order step. You always see, as you act, whether the act
was right.

## Build requirements

- A C++20 compiler (clang or gcc)
- CMake 3.16+
- ncurses with wide-character support (`ncursesw`) — the build prefers
  Homebrew's ncursesw on macOS automatically
- macOS, Linux, or native Windows through MSYS2 UCRT64. A 256-color terminal
  is strongly recommended: crystals render in their actual hues.

miniaudio is vendored in `third_party/` (public domain / MIT-0).

## Build

```
cmake -S . -B build
cmake --build build
```

### Windows Terminal (native)

Use [Windows Terminal](https://aka.ms/terminal) with the MSYS2 UCRT64 toolchain.
The bootstrap installs the compiler, CMake, Ninja, and `ncursesw` through
`winget`; if `winget` is unavailable, install [MSYS2](https://www.msys2.org/)
first. [Git for Windows](https://git-scm.com/download/win) is only needed to
clone the repository.

Open Windows Terminal PowerShell in the repository and run:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\bootstrap-windows.ps1 -Build
.\scripts\run-windows.ps1 --mute --seed 7
```

The launcher supplies MSYS2's DLL path, UTF-8 locale, and `xterm-256color`.
Keep the terminal at least 100x30; Cascadia Mono is a good default font.

## Run

```
./build/chroma
./build/chroma --seed 12345
./build/chroma --mute
```

The terminal must be at least 100x30. `--seed` makes the run deterministic.

## Tests

```
cd build && ctest --output-on-failure
```

## How a run works

A run is three Antes; each Ante is a Small, Big, and Boss Blind. Every Blind
starts with an empty Rack, a tray of 8 Crystals, 4 Turns, 3 Discards, and a
freshly shuffled copy of your Deck. The Rack is ignited and scored **once**;
reach the target or the run ends.

**The starting deck follows the color hierarchy: 22 crystals.** The three
primaries — Red, Yellow, Blue, the home trio — come in **three copies and
three sizes** (Huge/Big/Mid). The other naturals come in two (Big/Mid).
The five in-between shades come once, Mid only. That hierarchy is secretly
the harmonic one, it covers every dealt Order with slack (they need Red ×3
and naturals ×2 at worst), and the abundant primaries are exactly what the
scaling endgames feed on: spans, Doubler food, and the first six-crystal
Dynamo stacks. Sharps, Twins, and the rest arrive through Calibrations and
the Shop.

The target curve is learn → play → scale, and the Order alone is a floor,
never the win: Ante 1 asks 40/90/175 (one perfect Bright Trio *exactly*
clears the first Small; after that the Order falls short and something of
your own must fill the gap), Ante 2 asks 160/240/360, Ante 3 asks
**400/600/900** — numbers a plain Order can't reach. The late game runs on the systems that scale without limit:
**Pattern Levels** (repeatable +Points +Mult on a family, forever),
**Dynamo stacks** (×2 Mult per Dynamo on 6+ crystal sockets — duplicates
allowed, so five Dynamos is ×32), and **Polish** (+5 base Points per
purchase on one crystal, stacking endlessly). If the targets kept rising,
those builds could keep answering.

**Ante 1 is the on-ramp.** The Small Blind is the whole game in miniature:
**one socket, one blend** (target 40) — stack a recipe, watch it glow,
ignite. The Big Blind adds sequence: two sockets, a two-step Order (target
90 — two trios pay 80, so one must grow). The Boss opens the full four-step
Order on four sockets (target 175). From Ante 2 on, every Blind uses the
full Rack.

The Blind screen answers three questions, top to bottom: the **ORDER line**
(each step as its colored name — ✓ built, ▶ build now, · later) with the
current recipe as **chips** beneath it (bright = in tray, ✓ = placed, dim
? = not drawn), and the **score bar** under the Rack (green banked, yellow
staged, ┃ target notch).
Amber EXTRA marks appear only after the Order is filled. The event log is
hidden behind `L`; a single dim notice shows the latest message.

- Every Blind deals a visible **Order** such as
  `✓ Red → ▶ Rust → · Lime Dusk → · Rose`: the Blends the client wants, in
  order. The ▶ step's crystals carry a green ▲ in the tray. Fill the whole
  Order for bonus Points and +1 Mult — a floor to build past, never the
  whole answer.
- Each occupied socket scores its single strongest Blend, never its subsets.
  Sizes don't change a Blend's identity; they add span pay.
- The top crystal of each socket forms the **crest line** across the Rack:
  Bright/Dusk **Cascades** and **Stairways** score horizontally, and a Rack
  with both a Blend and a flow line earns the Craft bonus.
- Unmatched crystals are spent for nothing (`×`), and a non-scoring
  near-opposite **curdles**: −5 Points per clashing pair (`!`).
- After a clear: your piece loops with a toggleable groove, one
  **Calibration** (match the mystery crystal by ear; correct answers add it
  to your Deck), then the **Shop**.

### Shop

Modules (5 slots): Prism, Ripple, Ballast, Dynamo, Lens, Doubler, Panorama,
Looper. Charms (one per crystal): Split, Bond, Flow, Lone, Anchor, Linger →
Pillar. Plus Pattern Upgrades, exact Crystals, Polish (+5 base Points),
**Extra Socket** (always stocked, drifting price, up to 16 sockets), and the
one-time **Socket Splitter** (half sockets). `R` rerolls.

### Boss rules

One per Ante, no repeats: **THE PURIST** (single-Color sockets score zero),
**THE LIMIT** (3 crystals per Turn), **THE VOID** (one Color pays nothing),
**THE SEAL** (the final socket is closed).

### Learning from zero

**TUTORIAL: FROM ZERO** is one continuous journey: thirteen `CHROMA(1)`
man-page lessons with live sandboxes (poke, mix, trio, stairway, curdle,
receipt), then a 14-step screen tour, then a fully guided first Ante. The
`?` key gives escalating hints; `H` opens the Blend Book; the TURN SOLVER
panel shows the three strongest paths from your exact tray.

## Architecture

```
src/music.*    engine: recognition and scoring over the Rack (pure)
src/content.*  balance data: blend families, values, Modules, Charms, Bosses
src/theme.*    the fiction layer: Colors, Sizes, wheel math, recipes
src/game.*     run state, deck flow, placement, blind flow, shop, RNG
src/tui.*      ncurses rendering and input (all screens)
src/audio.*    procedural synthesis + miniaudio playback
tests/         assert-based suite (no ncurses, no audio)
```

---

## Designer's note (spoiler)

CHROMA is NOTEHAND (`../notehand`) with the music hidden. Every mechanic is
intact — the "disguise" is a pure presentation layer (`src/theme.*`):

- The twelve Colors are the twelve pitch classes in **chromatic ROYGBIV
  order**: the naturals are the rainbow (C=Red ... B=Violet), the sharps
  are the in-between shades — and the rainbow's two missing in-betweens
  are E–F and B–C, the diatonic half steps. Touching colors are semitones,
  ring partners are fifths, the primary triad is C major, and the exact
  opposite is the tritone. Mix hue behaves like paint; mix vividness is
  computed from true interval consonance.
- Sizes are octaves (Huge = octave 2). Blends are chords: Bright/Dusk/Bold/
  Tense map to major/minor/dominant/diminished; Trio/Quad/Quint/Hex/Sept
  count chord tones. Cascades are arpeggios, Stairways scale runs, the crest
  line is the melody, Orders are chord progressions (I–V–vi–IV and friends),
  and Calibration is interval ear training against A440.

Players finish a run being able to voice seventh chords, hear semitone
clashes, and follow progressions — without ever seeing a note name.

## Development

See [CLAUDE.md](CLAUDE.md) for the agent contract. Use short-lived
`feat/<slug>`, `fix/<slug>`, and `tune/<slug>` branches.

Every accepted commit advances [VERSION](VERSION): features advance MINOR;
fixes, tuning, docs, and build changes advance PATCH. The matching version
must be recorded in CHANGELOG.md and a playable main commit is tagged `vX.Y.Z`.

Private repo — do not publish.

When added, the remote will be a private GitHub repository.

## Unreleased

## v0.4.0
- feat: mouse multi-select in the tray — click raises crystals (◉), dragging any raised crystal moves the whole set onto a socket, Discard swaps the whole set; keyboard staging flow unchanged
- feat: every jargon term on the Blind screen is a hover explainer — ANTE, BLIND, TARGET, $, TURNS, DISCARDS, sockets, ORDER, recipe chips, SCORE/BANKED/STAGED, DRAW, MODULES, and the boss rule each open a plain-speech card; crystal hovers explain whichever marker (◉ ▸ ▲) the card wears

## v0.3.2
- fix: DRAW widget header now reads "DRAW n left · deck m" — a ×0 color meant "already drawn", not "not owned", and read as missing sharps

## v0.3.1
- tune: starter deck 20 → 22, distributed by the color hierarchy — primaries (Red/Yellow/Blue) ×3 in Huge/Big/Mid, other naturals ×2 in Big/Mid, in-betweens ×1 Mid; covers every Order (worst need Red×3/naturals×2) and seeds spans, Doubler, and Dynamo scaling

## v0.3.0
- fix: starter deck could not build Orders whose steps share colors (Am→F needs A and C twice); deck is now 20 crystals — Mid octave + Big naturals + a Huge Red keystone — the verified minimum for every dealt Order; A1 Boss eased 240→175 to match
- feat: Calibration is a comparison game — press 1–4 to hear each candidate, P replays the mystery alone, R the full sequence, Enter (or same key twice) locks in
- feat: placement flow — Space auto-hops to the next green crystal, finished Order steps hop the socket cursor, Tab jumps to greens, Enter skips the ignite confirm when clearly done
- feat: clean-solve lessons (no spam-throughs) with a spare-crystal warning; socket hovers and the lessons' recognition line now explain every hand name

## v0.2.0

- Native Windows Terminal support via MSYS2 UCRT64, with bootstrap and launcher scripts.

## v0.1.0

- Initial playable ASCII proof: full disguise layer, hue mixing, puzzle tutorial, guided ante, 3-ante run with on-ramp and scaling endgame.

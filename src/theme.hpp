#pragma once

// theme: the player-facing fiction of CHROMA. The engine underneath thinks in
// pitch classes, octaves, and chords; the player sees Colors, Sizes, and
// Blends. All translation from engine terms to fiction lives here so the
// disguise is consistent everywhere.
//
// The 12 pitch classes are laid on the wheel in CHROMATIC ROYGBIV order:
// the naturals are the rainbow everyone knows by heart, the sharps are the
// shades in between - and the two places the rainbow has no in-between
// (Yellow->Green, Violet->Red) are E-F and B-C, the scale's own half
// steps. The rainbow IS the scale. Relationships read as color craft:
//   - touching colors (semitones) crowd and SMEAR - dissonance
//   - spaced partners (fifths/fourths) RING       - consonance
//   - the major triad = Red Yellow Blue, the classic primary triad
//   - exact opposites strain (the tritone)        - maximum tension
// Mix hue behaves like paint; mix vividness is honest consonance.

#include <string>
#include <vector>

#include "music.hpp"

namespace notehand {

// Wheel position (0..11) of a pitch class: how many fifths from C.
int wheelPos(int pc);
// Inverse: the pitch class sitting at a wheel position.
int wheelPc(int pos);

// Color of a pitch class: "Red", "Rust", "Gold", ... (all 4 letters or less,
// so they fit the narrowest Rack cells).
std::string colorName(int pc);

// Size of an octave, biggest = deepest: "Huge" (octave 2), "Big", "Mid",
// "Small"... Big crystals hum low, like big bells.
std::string sizeName(int octave);
// One-glyph size mark: an orb whose fill drains as the hum gets keener
// (● Huge, ◕ Big, ◑ Mid, ◔ Small, ○ Wee).
std::string sizeGlyph(int octave);

// "Mid Red" — the full name of a crystal.
std::string crystalName(int midi);
// "◑Red" — the compact cell/card form.
std::string crystalShort(int midi);

// "Red Jade Rust": the colors a Blend needs, spelled from a root. Display
// twin of chordRecipe(). Empty for non-blend patterns.
std::string colorRecipe(PatternType t, int rootPc);

// xterm-256 color index for a pitch class (used when the terminal has 256
// colors), and an 8-color curses fallback.
int colorXterm256(int pc);
int colorCurses8(int pc);

// ---------------------------------------------------------------------------
// Hue mixing: stacked Colors combine into one real hue.
//
// Each pitch class is a point on the hue circle (wheelPos * 30 degrees). A
// mix is the circular mean of its members' unit vectors: the resultant angle
// is the blended hue, and the resultant magnitude (0..1) is how COHERENT the
// mix is. Because the wheel is in fifths order, this is musically honest:
// consonant sets cluster and mix vivid; dissonant sets pull apart and mix
// murky. A tritone cancels to grey.
// ---------------------------------------------------------------------------

// Hue angle of one pitch class, degrees 0..360.
double wheelHueDeg(int pc);

// Blended hue of a set of pitch classes (duplicates ignored). Returns the
// hue in degrees; *outStrength gets the 0..1 coherence of the mix.
double mixHue(const std::vector<int>& pcs, double* outStrength);

// Convert a mixed hue to a terminal color. Low strength washes toward grey.
int hueToXterm256(double hueDeg, double strength);
int hueToCurses8(double hueDeg);

}  // namespace notehand

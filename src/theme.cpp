#include "theme.hpp"

#include <cmath>
#include <set>

#include "content.hpp"

namespace notehand {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

// The wheel is chromatic ROYGBIV: pitch order IS spectral order.
int wheelPos(int pc) { return ((pc % 12) + 12) % 12; }

int wheelPc(int pos) { return ((pos % 12) + 12) % 12; }

std::string colorName(int pc) {
  // The naturals spell the rainbow everyone knows by heart - Red Orange
  // Yellow Green Blue Indigo Violet - and the five sharps are the colors
  // IN BETWEEN (Rust between Red and Orange, Amber between Orange and
  // Yellow...). Where the rainbow has no in-between (Yellow->Green,
  // Violet->Red) the scale has none either: those are E-F and B-C, the
  // natural half steps. The rainbow IS the scale.
  static const char* names[12] = {"Red",    "Rust",  "Orange", "Amber",
                                  "Yellow", "Green", "Teal",   "Blue",
                                  "Azure",  "Indigo", "Plum",  "Violet"};
  return names[((pc % 12) + 12) % 12];
}

// Physically honest: the bigger the crystal, the deeper its hum (octave 2 is
// the deepest register in the starting deck). Big bells ring low.
std::string sizeName(int octave) {
  if (octave <= 1) return "Vast";
  switch (octave) {
    case 2: return "Huge";
    case 3: return "Big";
    case 4: return "Mid";
    case 5: return "Small";
    default: return "Wee";
  }
}

// Fill = size = depth: a Huge crystal is a full orb, a Small one is nearly
// empty. Reads at a glance where bar heights did not.
std::string sizeGlyph(int octave) {
  if (octave <= 2) return "●";
  switch (octave) {
    case 3: return "◕";
    case 4: return "◑";
    case 5: return "◔";
    default: return "○";
  }
}

std::string crystalName(int midi) {
  int pc = ((midi % 12) + 12) % 12;
  int octave = midi / 12 - 1;
  return sizeName(octave) + " " + colorName(pc);
}

std::string crystalShort(int midi) {
  int pc = ((midi % 12) + 12) % 12;
  int octave = midi / 12 - 1;
  return sizeGlyph(octave) + colorName(pc);
}

std::string colorRecipe(PatternType t, int rootPc) {
  for (const auto& f : chordFamilies()) {
    if (f.type != t) continue;
    std::string s;
    for (int off : f.offsets) {
      if (!s.empty()) s += " ";
      s += colorName((rootPc + off) % 12);
    }
    return s;
  }
  return "";
}

int colorXterm256(int pc) {
  // Spectral hues, C=Red rising through the rainbow to B=Violet.
  static const int codes[12] = {196, 202, 208, 214, 220, 40,
                                37,  27,  33,  57,  129, 165};
  return codes[wheelPos(pc)];
}

int colorCurses8(int pc) {
  // COLOR_RED=1 GREEN=2 YELLOW=3 BLUE=4 MAGENTA=5 CYAN=6 WHITE=7
  static const int codes[12] = {1, 1, 3, 3, 3, 2, 6, 4, 6, 4, 5, 5};
  return codes[wheelPos(pc)];
}

double wheelHueDeg(int pc) {
  // Hand-placed spectral angles: the warm colors crowd like the real
  // rainbow, greens and blues spread out.
  static const double degs[12] = {0,   18,  35,  48,  60,  120,
                                  165, 225, 243, 260, 280, 300};
  return degs[wheelPos(pc)];
}

double mixHue(const std::vector<int>& pcs, double* outStrength) {
  std::set<int> uniq;
  for (int pc : pcs) uniq.insert(((pc % 12) + 12) % 12);
  if (uniq.empty()) {
    if (outStrength) *outStrength = 0.0;
    return 0.0;
  }
  // The HUE mixes like paint: circular mean of the members' spectral
  // angles (red + yellow leans orange, red + blue leans violet).
  double x = 0.0, y = 0.0;
  for (int pc : uniq) {
    double a = wheelHueDeg(pc) * kPi / 180.0;
    x += std::cos(a);
    y += std::sin(a);
  }
  double hue = 0.0;
  if (x * x + y * y > 1e-12) {
    hue = std::atan2(y, x) * 180.0 / kPi;
    if (hue < 0.0) hue += 360.0;
  }
  // The VIVIDNESS is honest consonance, not geometry: touching semitones
  // smear hard, the tritone strains, seconds blur a little; thirds,
  // fourths, and fifths cost nothing.
  double dissonance = 0.0;
  int pairs = 0;
  for (auto a = uniq.begin(); a != uniq.end(); ++a) {
    for (auto b = std::next(a); b != uniq.end(); ++b) {
      int d = std::abs(*a - *b);
      d = std::min(d, 12 - d);
      ++pairs;
      if (d == 1) dissonance += 1.0;
      else if (d == 6) dissonance += 0.8;
      else if (d == 2) dissonance += 0.45;
    }
  }
  double strength =
      pairs == 0 ? 1.0
                 : std::max(0.0, 1.0 - dissonance / static_cast<double>(pairs));
  if (outStrength) *outStrength = strength;
  return hue;
}

int hueToXterm256(double hueDeg, double strength) {
  if (strength < 0.15) return 246;  // fully cancelled: a washed-out grey
  // Saturation follows coherence, so tight blends glow vivid and sprawling
  // ones fade. Value stays high: this paints light, not pigment.
  double s = 0.35 + 0.65 * std::min(1.0, strength);
  double h = hueDeg / 60.0;
  int i = static_cast<int>(h) % 6;
  double f = h - std::floor(h);
  double v = 1.0;
  double p = v * (1.0 - s);
  double q = v * (1.0 - s * f);
  double t = v * (1.0 - s * (1.0 - f));
  double r, g, b;
  switch (i) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
  auto level = [](double c) { return static_cast<int>(std::lround(c * 5.0)); };
  return 16 + 36 * level(r) + 6 * level(g) + level(b);
}

int hueToCurses8(double hueDeg) {
  int bucket = static_cast<int>(std::lround(hueDeg / 60.0)) % 6;
  switch (bucket) {
    case 0: return 1;  // red
    case 1: return 3;  // yellow
    case 2: return 2;  // green
    case 3: return 6;  // cyan
    case 4: return 4;  // blue
    default: return 5; // magenta
  }
}

}  // namespace notehand

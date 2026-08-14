#include "content.hpp"

#include <algorithm>
#include <cassert>

namespace notehand {

// ---------------------------------------------------------------------------
// Patterns
//
// The base curve is deliberately compressed and follows resource commitment:
// a triad needs three unique pitch classes, a seventh four, a ninth five, an
// eleventh six, a thirteenth seven. All base Mult is 1 — the huge numbers
// must come from Pattern Levels, Note Effects, and Instruments. These are
// starting values for playtesting, not sacred.
// ---------------------------------------------------------------------------

namespace {

// Naming scheme, so the vocabulary stays learnable: quality is a mood word
// (BRIGHT = major, DUSK = minor, BOLD = dominant, TENSE = diminished), size
// is a count word (TRIO, QUAD, QUINT, HEX, SEPT). "Red Bright Trio" carries
// exactly the information "C major" does.
constexpr std::array<PatternDefinition, kPatternTypeCount> kPatternDefs = {{
    {PatternType::Single, "SPARK", 5, 1, 5, 1},
    {PatternType::Interval, "PAIR", 5, 1, 5, 1},
    {PatternType::Unison, "TWINS", 10, 1, 5, 1},
    {PatternType::PerfectFifth, "RING", 10, 1, 5, 1},
    {PatternType::Octave, "MIRROR", 10, 1, 5, 1},
    {PatternType::MajorTriad, "BRIGHT TRIO", 15, 1, 5, 1},
    {PatternType::MinorTriad, "DUSK TRIO", 15, 1, 5, 1},
    {PatternType::DiminishedTriad, "TENSE TRIO", 15, 1, 5, 1},
    {PatternType::AugmentedTriad, "STRANGE TRIO", 15, 1, 5, 1},
    {PatternType::Sus2Triad, "OPEN TRIO", 15, 1, 5, 1},
    {PatternType::Sus4Triad, "WIDE TRIO", 15, 1, 5, 1},
    {PatternType::DominantSeventh, "BOLD QUAD", 20, 1, 5, 1},
    {PatternType::MajorSeventh, "BRIGHT QUAD", 20, 1, 5, 1},
    {PatternType::MinorSeventh, "DUSK QUAD", 20, 1, 5, 1},
    {PatternType::DiminishedSeventh, "TENSE QUAD", 20, 1, 5, 1},
    {PatternType::HalfDiminishedSeventh, "FRAIL QUAD", 20, 1, 5, 1},
    {PatternType::MinorMajorSeventh, "TWIST QUAD", 20, 1, 5, 1},
    {PatternType::MajorSixth, "GILT QUAD", 20, 1, 5, 1},
    {PatternType::MinorSixth, "SHADE QUAD", 20, 1, 5, 1},
    {PatternType::DominantNinth, "BOLD QUINT", 25, 1, 5, 1},
    {PatternType::MajorNinth, "BRIGHT QUINT", 25, 1, 5, 1},
    {PatternType::MinorNinth, "DUSK QUINT", 25, 1, 5, 1},
    {PatternType::DominantEleventh, "BOLD HEX", 30, 1, 5, 1},
    {PatternType::MajorEleventh, "BRIGHT HEX", 30, 1, 5, 1},
    {PatternType::MinorEleventh, "DUSK HEX", 30, 1, 5, 1},
    {PatternType::DominantThirteenth, "BOLD SEPT", 35, 1, 5, 1},
    {PatternType::MajorThirteenth, "BRIGHT SEPT", 35, 1, 5, 1},
    {PatternType::MinorThirteenth, "DUSK SEPT", 35, 1, 5, 1},
    {PatternType::MajorArpeggio, "BRIGHT CASCADE", 15, 1, 5, 1},
    {PatternType::MinorArpeggio, "DUSK CASCADE", 15, 1, 5, 1},
    {PatternType::ScaleRun, "STAIRWAY", 10, 1, 5, 1},
}};

}  // namespace

const PatternDefinition& patternDefinition(PatternType t) {
  return kPatternDefs[static_cast<int>(t)];
}

long long patternPointsAtLevel(PatternType t, int level) {
  const auto& d = patternDefinition(t);
  return d.basePoints + d.pointsPerLevel * (level - 1);
}

long long patternMultAtLevel(PatternType t, int level) {
  const auto& d = patternDefinition(t);
  return d.baseMult + d.multPerLevel * (level - 1);
}

long long horizontalLengthBonus(int length) {
  return 5LL * (std::min(length, 5) - 3);
}

std::string patternExplanation(PatternType t) {
  switch (t) {
    case PatternType::Single:
      return "Spark: one lone Color in a socket.";
    case PatternType::Interval:
      return "Pair: two different Colors stacked, like Red + Yellow.";
    case PatternType::Unison:
      return "Twins: the exact same crystal twice in one socket.";
    case PatternType::PerfectFifth:
      return "Ring: two colors from across the wheel that lock as one - "
             "like Red + Blue. Spaced partners always ring.";
    case PatternType::Octave:
      return "Mirror: the same Color in different sizes, like Big Red + "
             "Mid Red.";
    case PatternType::MajorTriad:
      return "Bright Trio: a color, its ring partner, and a bright accent "
             "- Red Yellow Blue, the three primaries. Confident glow.";
    case PatternType::MinorTriad:
      return "Dusk Trio: swap the bright accent for the moody in-between - "
             "Red Amber Blue. Softer, cloudier glow.";
    case PatternType::DiminishedTriad:
      return "Tense Trio: a tight, uneasy set, like Violet Orange Green. "
             "It hums with tension.";
    case PatternType::AugmentedTriad:
      return "Strange Trio: three accents and no anchor, like Red Yellow "
             "Azure. Unsettled.";
    case PatternType::Sus2Triad:
      return "Open Trio: the accent steps aside, like Red Orange Blue. "
             "Open, unresolved.";
    case PatternType::Sus4Triad:
      return "Wide Trio: the accent leans the other way, like Red Green "
             "Blue. Suspended.";
    case PatternType::MajorArpeggio:
      return "Bright Cascade: Bright Trio colors laid across sockets in a "
             "row - Red, Yellow, Blue across time.";
    case PatternType::MinorArpeggio:
      return "Dusk Cascade: Dusk Trio colors laid across sockets in a row.";
    case PatternType::ScaleRun:
      return "Stairway: 3+ crest crystals stepping one direction across "
             "sockets, each one small step apart.";
    default: {
      // Larger blend families share a generic explanation.
      for (const auto& f : chordFamilies()) {
        if (f.type != t) continue;
        std::string s = patternDefinition(t).name;
        s += ": a Blend of " + std::to_string(f.offsets.size()) +
             " unique Colors. More Colors, more Points.";
        return s;
      }
      return "";
    }
  }
}

const std::vector<ChordFamilyDefinition>& chordFamilies() {
  // Order matters only for ties (same size, same card count): earlier wins.
  // Sevenths are listed before sixths so A minor 7th beats C major 6th on
  // their shared pitch class set.
  static const std::vector<ChordFamilyDefinition> families = {
      {PatternType::MajorTriad, ChordQuality::Major, {0, 4, 7}},
      {PatternType::MinorTriad, ChordQuality::Minor, {0, 3, 7}},
      {PatternType::DiminishedTriad, ChordQuality::Diminished, {0, 3, 6}},
      {PatternType::AugmentedTriad, ChordQuality::Augmented, {0, 4, 8}},
      {PatternType::Sus2Triad, ChordQuality::Suspended, {0, 2, 7}},
      {PatternType::Sus4Triad, ChordQuality::Suspended, {0, 5, 7}},
      {PatternType::DominantSeventh, ChordQuality::Dominant, {0, 4, 7, 10}},
      {PatternType::MajorSeventh, ChordQuality::Major, {0, 4, 7, 11}},
      {PatternType::MinorSeventh, ChordQuality::Minor, {0, 3, 7, 10}},
      {PatternType::DiminishedSeventh, ChordQuality::Diminished, {0, 3, 6, 9}},
      {PatternType::HalfDiminishedSeventh, ChordQuality::Diminished,
       {0, 3, 6, 10}},
      {PatternType::MinorMajorSeventh, ChordQuality::Minor, {0, 3, 7, 11}},
      {PatternType::MajorSixth, ChordQuality::Major, {0, 4, 7, 9}},
      {PatternType::MinorSixth, ChordQuality::Minor, {0, 3, 7, 9}},
      {PatternType::DominantNinth, ChordQuality::Dominant, {0, 2, 4, 7, 10}},
      {PatternType::MajorNinth, ChordQuality::Major, {0, 2, 4, 7, 11}},
      {PatternType::MinorNinth, ChordQuality::Minor, {0, 2, 3, 7, 10}},
      {PatternType::DominantEleventh, ChordQuality::Dominant,
       {0, 2, 4, 5, 7, 10}},
      {PatternType::MajorEleventh, ChordQuality::Major, {0, 2, 4, 5, 7, 11}},
      {PatternType::MinorEleventh, ChordQuality::Minor, {0, 2, 3, 5, 7, 10}},
      {PatternType::DominantThirteenth, ChordQuality::Dominant,
       {0, 2, 4, 5, 7, 9, 10}},
      {PatternType::MajorThirteenth, ChordQuality::Major,
       {0, 2, 4, 5, 7, 9, 11}},
      {PatternType::MinorThirteenth, ChordQuality::Minor,
       {0, 2, 3, 5, 7, 9, 10}},
  };
  return families;
}

std::string chordRecipe(PatternType t, int rootPc) {
  for (const auto& f : chordFamilies()) {
    if (f.type != t) continue;
    std::string s;
    for (int off : f.offsets) {
      if (!s.empty()) s += " ";
      s += pitchClassName((rootPc + off) % 12);
    }
    return s;
  }
  return "";
}

// ---------------------------------------------------------------------------
// Instruments
// ---------------------------------------------------------------------------

namespace {

constexpr std::array<InstrumentDefinition, kInstrumentCount> kInstrumentDefs = {{
    {InstrumentType::Piano, "Prism", 5,
     "Bright and Dusk Blends gain +4 Mult."},
    {InstrumentType::Harp, "Ripple", 5,
     "Cascades and Stairways gain +4 Mult."},
    {InstrumentType::UprightBass, "Ballast", 4,
     "The deepest crystal of every Blend gains +10 Points."},
    {InstrumentType::Organ, "Dynamo", 7,
     "Sockets holding 6 or more Crystals multiply Mult by 2."},
    {InstrumentType::Minimalist, "Lens", 6,
     "Patterns using 2 or fewer Crystals gain +8 Mult."},
    {InstrumentType::Octaver, "Doubler", 5,
     "Each doubled Blend color gains +5 Points."},
    {InstrumentType::GrandPiano, "Panorama", 6,
     "Blends spanning at least 2 sizes gain +6 Mult."},
    {InstrumentType::Looper, "Looper", 8,
     "The first panel is evaluated again."},
}};

}  // namespace

const InstrumentDefinition& instrumentDefinition(InstrumentType t) {
  return kInstrumentDefs[static_cast<int>(t)];
}

// ---------------------------------------------------------------------------
// Note Effects
// ---------------------------------------------------------------------------

namespace {

constexpr std::array<NoteEffectDefinition, kNoteEffectCount> kNoteEffectDefs = {{
    {NoteEffectType::Echo, "Split", "SPL",
     "This crystal may be socketed twice in one Turn."},
    {NoteEffectType::ChordBonus, "Bond", "BND",
     "+15 Points when scoring as part of a Blend."},
    {NoteEffectType::ArpeggioBonus, "Flow", "FLW",
     "+2 Mult when this crystal is a crest note of a Cascade or Stairway."},
    {NoteEffectType::SoloBonus, "Lone", "LON",
     "+4 Mult when this crystal is alone in its socket and scores."},
    {NoteEffectType::RootBonus, "Anchor", "ANC",
     "+10 Points when this crystal is the deepest in a Blend."},
    {NoteEffectType::Sustain, "Linger", "LNG",
     "Holds into the following socket: the tail keeps forming Blends, span "
     "and clashes, but pays its Points only once. Apply Linger again to "
     "grow it into a Pillar."},
    {NoteEffectType::WholeNote, "Pillar", "PIL",
     "Holds through the next three sockets: a standing glow. Tails form "
     "Blends but pay no extra Points and don't feed the Dynamo."},
}};

}  // namespace

const NoteEffectDefinition& noteEffectDefinition(NoteEffectType t) {
  return kNoteEffectDefs[static_cast<int>(t)];
}

// ---------------------------------------------------------------------------
// Board upgrades
// ---------------------------------------------------------------------------

namespace {

constexpr std::array<BoardUpgradeDefinition, kBoardUpgradeCount>
    kBoardUpgradeDefs = {{
        {BoardUpgradeType::ExtraBeat, "Extra Socket", 4,
         "Adds ONE socket to the Rack (uneven racks welcome). Always "
         "stocked - but the price drifts from shop to shop."},
        {BoardUpgradeType::DoubleTime, "Socket Splitter", 10,
         "Special upgrade: unlocks half sockets, splitting every socket in "
         "two."},
    }};

}  // namespace

const BoardUpgradeDefinition& boardUpgradeDefinition(BoardUpgradeType t) {
  return kBoardUpgradeDefs[static_cast<int>(t)];
}

// ---------------------------------------------------------------------------
// Boss rules
// ---------------------------------------------------------------------------

namespace {

constexpr std::array<BossRuleDefinition, kBossRuleCount> kBossRuleDefs = {{
    {BossRuleType::TheChoir, "THE PURIST",
     "Sockets holding only one distinct Color score zero."},
    {BossRuleType::TheTrio, "THE LIMIT",
     "You may socket at most three Crystals per Turn."},
    {BossRuleType::TheMute, "THE VOID",
     "One Color adds no Points and its Charms are disabled."},
    {BossRuleType::TheCut, "THE SEAL",
     "The Rack's final socket is sealed: nothing can be placed there."},
}};

}  // namespace

const BossRuleDefinition& bossRuleDefinition(BossRuleType t) {
  assert(t != BossRuleType::None);
  return kBossRuleDefs[static_cast<int>(t)];
}

// ---------------------------------------------------------------------------
// Blinds
//
// With compressed base values and base Mult 1, an unupgraded Board yields
// roughly 30-80 Points. Targets stay low early and rise steeply enough that
// clearing later Antes requires Levels, Instruments, and deck construction.
// ---------------------------------------------------------------------------

long long blindTarget(int ante, BlindType type) {
  // The curve starts tiny and ends huge. Ante 1 is the on-ramp (shrunken
  // Racks, single blends). Ante 2 is the honest full game (fill the Order,
  // grow the Rack). Ante 3 demands a scaling build - the strategies that
  // could keep climbing forever if targets did: Pattern Levels (repeatable
  // +Points +Mult), Dynamo stacks (x2 Mult per Dynamo on 6+ crystal
  // sockets, duplicates allowed), and endless Polish on key crystals.
  // Tuned so the Order alone is never a comfortable win, only a floor:
  //   A1 Small  40 = exactly one Bright Trio + its Order bonus. No slack.
  //   A1 Big    90 = two trios + bonus is 80: one socket must grow to a
  //                  QUAD (or find span/polish). The first creative step.
  //   A1 Boss  240 = a full Order is 160: quads, a flow line, or bought
  //                  sockets must make up the rest.
  //   A1 Boss  175 = a full Order is 160: spans and one grown blend
  //                  close the gap. Hard but honest with the starter deck.
  static const long long kTargets[3][3] = {
      {40, 90, 175},     // learn: the Order is the floor, not the win
      {160, 240, 360},   // play: order + a real build
      {400, 600, 900},   // scale: only scaling engines answer
  };
  int a = ante < 1 ? 1 : (ante > 3 ? 3 : ante);
  return kTargets[a - 1][static_cast<int>(type)];
}

int blindReward(BlindType type) {
  switch (type) {
    case BlindType::Small: return 3;
    case BlindType::Big: return 4;
    case BlindType::Boss: return 5;
  }
  return 0;
}

const char* blindName(BlindType type) {
  switch (type) {
    case BlindType::Small: return "SMALL BLIND";
    case BlindType::Big: return "BIG BLIND";
    case BlindType::Boss: return "BOSS BLIND";
  }
  return "";
}

}  // namespace notehand

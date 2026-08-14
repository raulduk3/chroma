#pragma once

// content: centralized Pattern, chord family, Instrument, Note Effect, Boss,
// Blind, Board upgrade and Shop definitions. Pure data, no ncurses, no audio.
// All balance numbers live here so they can be tuned after playtesting.

#include <array>
#include <string>
#include <vector>

#include "music.hpp"

namespace notehand {

// ---------------------------------------------------------------------------
// Patterns
// ---------------------------------------------------------------------------

struct PatternDefinition {
  PatternType type;
  const char* name;          // "DOMINANT 7TH"
  long long basePoints;      // level 1 values (horizontal: at minimum length)
  long long baseMult;        // always 1: Mult comes from the run build
  long long pointsPerLevel;  // added per level above 1
  long long multPerLevel;
};

const PatternDefinition& patternDefinition(PatternType t);
long long patternPointsAtLevel(PatternType t, int level);
long long patternMultAtLevel(PatternType t, int level);
// Horizontal Patterns grow with length: +5 Points per melody note beyond
// three, capped at five notes.
long long horizontalLengthBonus(int length);

// One-line beginner explanation shown the first time a Pattern scores in a run.
std::string patternExplanation(PatternType t);

// Chord families as data: recognition never hardcodes a chord. New families
// are added here without touching the scoring engine.
struct ChordFamilyDefinition {
  PatternType type;
  ChordQuality quality;
  std::vector<int> offsets;  // pitch class offsets from the root
};

const std::vector<ChordFamilyDefinition>& chordFamilies();

// "G B D F A": the pitch classes a chord family needs, spelled from a root.
// Empty for non-chord patterns.
std::string chordRecipe(PatternType t, int rootPc);

// ---------------------------------------------------------------------------
// Instruments
// ---------------------------------------------------------------------------

struct InstrumentDefinition {
  InstrumentType type;
  const char* name;
  int cost;
  const char* description;
};

const InstrumentDefinition& instrumentDefinition(InstrumentType t);
inline constexpr int kInstrumentCount = static_cast<int>(InstrumentType::Count);
inline constexpr int kInstrumentSlots = 5;

// ---------------------------------------------------------------------------
// Note Effects
// ---------------------------------------------------------------------------

struct NoteEffectDefinition {
  NoteEffectType type;
  const char* name;         // "Echo"
  const char* shortLabel;   // "ECH"
  const char* description;
};

const NoteEffectDefinition& noteEffectDefinition(NoteEffectType t);
inline constexpr int kNoteEffectCount = static_cast<int>(NoteEffectType::Count);
inline constexpr int kNoteEffectServiceCost = 4;
inline constexpr int kPatternUpgradeCost = 4;
inline constexpr int kNoteCardCost = 3;
inline constexpr int kNoteTuningCost = 3;
inline constexpr int kExtraBeatBaseCost = 4;
inline constexpr int kMaxTotalBeats = 8;  // 4 base + up to 4 bought
inline constexpr int kNoteTuningBonus = 5;  // base Points added per tuning

// ---------------------------------------------------------------------------
// Board upgrades
// ---------------------------------------------------------------------------

enum class BoardUpgradeType : int { ExtraBeat = 0, DoubleTime, Count };

struct BoardUpgradeDefinition {
  BoardUpgradeType type;
  const char* name;
  int cost;
  const char* description;
};

const BoardUpgradeDefinition& boardUpgradeDefinition(BoardUpgradeType t);
inline constexpr int kBoardUpgradeCount =
    static_cast<int>(BoardUpgradeType::Count);

// ---------------------------------------------------------------------------
// Boss rules
// ---------------------------------------------------------------------------

struct BossRuleDefinition {
  BossRuleType type;
  const char* name;         // "THE CHOIR"
  const char* description;
};

const BossRuleDefinition& bossRuleDefinition(BossRuleType t);
inline constexpr int kBossRuleCount = static_cast<int>(BossRuleType::Count);

// ---------------------------------------------------------------------------
// Blinds and placement economy
// ---------------------------------------------------------------------------

inline constexpr int kAnteCount = 3;
inline constexpr int kHandSize = 8;
inline constexpr int kTurnsPerBlind = 4;       // Placement Turns per Blind
inline constexpr int kDiscardsPerBlind = 3;
inline constexpr int kMaxPlacementsPerTurn = 5;
inline constexpr int kMaxStackHeight = 9;      // note cards per time position
inline constexpr int kMaxMeasures = 4;         // 16 quarter-note beats
inline constexpr int kStartingMoney = 4;

long long blindTarget(int ante, BlindType type);   // ante is 1-based
int blindReward(BlindType type);                   // $3 / $4 / $5
const char* blindName(BlindType type);             // "SMALL BLIND" ...

}  // namespace notehand

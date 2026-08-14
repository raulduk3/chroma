#pragma once

// music: MIDI/frequency conversion, Board pattern recognition, and pure score
// calculation. This module must not depend on ncurses or audio.
//
// The scoring object is a Board: a horizontal line of time positions where
// horizontal position is time and vertical stacking is harmony. Each occupied
// position scores its single strongest vertical Pattern (stacks are reduced to
// unique pitch classes for chord identity; subsets never score separately),
// and the melody line (top note of each occupied position) can additionally
// form horizontal Patterns: Arpeggios and Scale Runs.
//
// Scoring model: SCORE = POINTS x MULT. Base Pattern values are compressed
// (all base Mult is 1); the big numbers come from Pattern Levels, Note
// Effects, and Instruments — the run build, not raw theory.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace notehand {

inline constexpr const char* kGameTitle = "CHROMA";

// ---------------------------------------------------------------------------
// Core enums
// ---------------------------------------------------------------------------

enum class PitchClass : int {
  C = 0, Cs, D, Ds, E, F, Fs, G, Gs, A, As, B
};

enum class PatternType : int {
  // Vertical, non-chord
  Single = 0,
  Interval,
  Unison,
  PerfectFifth,
  Octave,
  // Vertical chord families (contiguous range: MajorTriad..MinorThirteenth).
  MajorTriad,
  MinorTriad,
  DiminishedTriad,
  AugmentedTriad,
  Sus2Triad,
  Sus4Triad,
  DominantSeventh,
  MajorSeventh,
  MinorSeventh,
  DiminishedSeventh,
  HalfDiminishedSeventh,
  MinorMajorSeventh,
  MajorSixth,
  MinorSixth,
  DominantNinth,
  MajorNinth,
  MinorNinth,
  DominantEleventh,
  MajorEleventh,
  MinorEleventh,
  DominantThirteenth,
  MajorThirteenth,
  MinorThirteenth,
  // Horizontal (successive time positions, melody line)
  MajorArpeggio,
  MinorArpeggio,
  ScaleRun,
  Count
};

inline constexpr int kPatternTypeCount = static_cast<int>(PatternType::Count);

enum class ChordQuality : int {
  Major = 0, Minor, Dominant, Diminished, Augmented, Suspended, Other
};

enum class NoteEffectType : int {
  Echo = 0, ChordBonus, ArpeggioBonus, SoloBonus, RootBonus, Sustain,
  WholeNote, Count
};

enum class InstrumentType : int {
  Piano = 0,      // Major and Minor chords gain +4 Mult
  Harp,           // Arpeggios and Scale Runs gain +4 Mult
  UprightBass,    // The lowest note of every chord gains +10 Points
  Organ,          // Beats holding 6+ Note Cards multiply Mult by 2
  Minimalist,     // Patterns using 2 or fewer Note Cards gain +8 Mult
  Octaver,        // Each doubled chord tone gains +5 Points
  GrandPiano,     // Chords spanning 2+ octaves gain +6 Mult
  Looper,         // The first measure is evaluated again
  Count
};

enum class BlindType : int { Small = 0, Big, Boss };

enum class BossRuleType : int {
  None = -1, TheChoir = 0, TheTrio, TheMute, TheCut, Count
};

// ---------------------------------------------------------------------------
// Note data
// ---------------------------------------------------------------------------

struct NoteCard {
  int id = 0;                            // stable unique id within the run
  int pitchClass = 0;                    // 0..11
  int octave = 0;                        // scientific pitch notation octave
  std::optional<NoteEffectType> effect;  // at most one Note Effect
  int basePoints = 0;                    // added when this card scores

  int midi() const { return (octave + 1) * 12 + pitchClass; }
};

double midiToFrequency(int midi);
std::string pitchClassName(int pc);   // "C", "C#", ...
std::string noteName(int midi);       // "C#4"

// ---------------------------------------------------------------------------
// Board structure
// ---------------------------------------------------------------------------

// Board shape is configurable state, not a hardcoded assumption. The MVP
// starts at 4/4, one measure, quarter-note positions.
struct BoardConfig {
  int measures = 1;
  int beatsPerMeasure = 4;
  int subdivisions = 1;  // 1 = quarter notes, 2 = eighth notes
  int extraBeats = 0;    // bought one at a time; odd meters welcome

  int totalBeats() const { return measures * beatsPerMeasure + extraBeats; }
  int positions() const { return totalBeats() * subdivisions; }
  int positionsPerMeasure() const { return beatsPerMeasure * subdivisions; }
};

// One four-beat phrase the game can teach without requiring the player to
// know a key, scale, or Roman numeral.
struct SongMapStep {
  int rootPc = 0;
  PatternType type = PatternType::MajorTriad;
};

// One note placed on the Board, decorated for scoring.
struct BoardNote {
  int cardId = 0;
  int pitchClass = 0;
  int midi = 0;
  std::optional<NoteEffectType> effect;
  int basePoints = 0;
  bool muted = false;        // THE MUTE boss rule: no Points, effects disabled
  bool sustainTail = false;  // a held continuation: forms chords, range and
                             // clashes, but pays its Points only once
};

// columns[t] is the stack of notes sounding at time position t (may be empty;
// empty positions are rests).
using BoardColumns = std::vector<std::vector<BoardNote>>;

// ---------------------------------------------------------------------------
// Pattern recognition
// ---------------------------------------------------------------------------

struct VerticalMatch {
  PatternType type = PatternType::Single;
  int rootPc = -1;               // root pitch class for chords, else -1
  int column = 0;
  std::vector<int> scoringIdx;   // indices into columns[column] that score
};

struct MelodyRef {
  int column = 0;
  int noteIdx = 0;  // index into columns[column]: the top (highest) note
};

struct HorizontalMatch {
  PatternType type = PatternType::MajorArpeggio;
  int rootPc = -1;               // arpeggio root, -1 for scale runs
  int startColumn = 0;
  int endColumn = 0;             // inclusive
  std::vector<MelodyRef> melody; // the melody notes forming the pattern
};

struct BoardAnalysis {
  // One entry per column; nullopt for empty columns. A lone Single consumed
  // by a horizontal Pattern is suppressed (no melody double-dipping).
  std::vector<std::optional<VerticalMatch>> vertical;
  // Non-overlapping, left to right.
  std::vector<HorizontalMatch> horizontal;
};

bool isChordPattern(PatternType t);       // any chord family
bool isHorizontalPattern(PatternType t);  // arpeggio or scale run
ChordQuality chordQuality(PatternType t); // Other for non-chords
std::string patternName(PatternType t);   // "BOLD QUAD"
// Player-facing: "RED BRIGHT TRIO", "STAIRWAY", ... (root spelled as its
// wheel Color, never a note letter).
std::string patternDisplayName(PatternType t, int rootPc);

// Index of the highest note in a non-empty stack (the melody note).
int topNoteIndex(const std::vector<BoardNote>& stack);

// Additive Points for a Pattern's register span (lowest to highest scoring
// pitch): +2 per octave spanned, capped at +8. Never multiplicative.
long long rangeBonusPoints(int semitoneSpan);

// Full Board recognition. Strongest-Pattern rule: one Pattern per beat, no
// subsets; greedy non-overlapping horizontal Patterns over the melody line;
// rests break melodic sequences.
BoardAnalysis analyzeBoard(const BoardColumns& columns);

// Teaching aid: for a stack holding exactly two pitch classes, finds the one
// pitch class that would complete a triad. Returns false if none applies.
bool triadCompletion(const std::vector<BoardNote>& stack, int* missingPc,
                     PatternType* outType, int* outRoot);

// Dissonance: a non-scoring note a semitone from any other pitch class on
// its beat is a harsh clash. Legitimate chords never clash (a major 7th's
// B-against-C is fine because both notes score). Returns per-note flags and
// the count of unique clashing pitch-class pairs (each costs Points).
std::vector<bool> clashFlags(const std::vector<BoardNote>& stack,
                             const std::vector<int>& scoringIdx);
int clashPairCount(const std::vector<BoardNote>& stack,
                   const std::vector<int>& scoringIdx);
inline constexpr long long kClashPenalty = 5;
inline constexpr long long kArrangementBonusPoints = 10;
inline constexpr long long kArrangementBonusMult = 1;
// A complete, familiar four-chord phrase. This is deliberately large enough
// that a beginner who follows the Song Map can clear the first Boss without
// having to reverse-engineer scoring from isolated green cards.
inline constexpr long long kSongLoopBonusPoints = 20;
inline constexpr long long kSongLoopBonusMult = 1;

// ---------------------------------------------------------------------------
// Scoring
// ---------------------------------------------------------------------------

struct ScoreEvent {
  std::string label;    // one scoring-log line
  long long points = 0; // running Points after this event
  long long mult = 0;   // running Mult after this event
};

struct ScoreBreakdown {
  long long points = 0;
  long long mult = 1;
  long long total = 0;
  int scoringNotes = 0;  // note cards participating in any scoring Pattern
  std::vector<ScoreEvent> events;
};

struct BoardScoreContext {
  BoardColumns columns;
  BoardAnalysis analysis;                   // from analyzeBoard(columns)
  BoardConfig config;                       // for Looper's measure boundary
  std::vector<int> patternLevels;           // size kPatternTypeCount, >= 1
  std::vector<InstrumentType> instruments;  // left to right
  BossRuleType bossRule = BossRuleType::None;
  // Defaults keep pure scoring callers useful; each Blind replaces this with
  // its dealt Song Map.
  std::vector<SongMapStep> songMap = {{0, PatternType::MajorTriad},
                                      {7, PatternType::MajorTriad},
                                      {9, PatternType::MinorTriad},
                                      {5, PatternType::MajorTriad}};
};

// The one Perform of a Blind. Points accumulate additively; Mult starts at 1
// and grows only through Pattern Levels, Note Effects, and Instruments.
ScoreBreakdown scoreBoard(const BoardScoreContext& ctx);

}  // namespace notehand

#pragma once

// game: run state, Deck flow, Board placement, Blind flow, Shop purchases,
// Audition results and deterministic RNG. No ncurses, no audio.

#include <array>
#include <cstdint>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "content.hpp"
#include "music.hpp"

namespace notehand {

enum class ScreenType {
  MainMenu,
  HowToPlay,
  Blind,
  Pause,
  BlindResult,
  Audition,
  Shop,
  DeckBrowser,
  InstrumentReplace,
  Victory,
  Defeat,
};

// One staged/committed placement: a hand card into a board column. An Echo
// card may appear in two placements within the same Hand.
struct Placement {
  int handIndex = 0;
  int column = 0;
};

struct BlindState {
  BlindType type = BlindType::Small;
  long long target = 0;
  long long score = 0;           // final Perform score
  bool performed = false;
  int turnsLeft = kTurnsPerBlind;
  int discardsLeft = kDiscardsPerBlind;
  std::vector<NoteCard> drawPile;     // back() is the next card drawn
  std::vector<NoteCard> discardPile;
  std::vector<NoteCard> hand;
  std::vector<std::vector<NoteCard>> board;  // board[t] = stack at position t
  std::vector<SongMapStep> songMap;          // a different familiar phrase each Blind
  std::string songMapName;
  BossRuleType bossRule = BossRuleType::None;
  int mutedPc = -1;                   // THE MUTE target pitch class
  int disabledFrom = -1;              // THE CUT: columns >= this are silenced
  ScoreBreakdown result;              // filled by performBlind

  int maxPlacements() const {
    return bossRule == BossRuleType::TheTrio ? 3 : kMaxPlacementsPerTurn;
  }
};

struct ShopOffer {
  enum class Kind {
    Instrument,
    PatternUpgrade,
    NoteEffectService,
    NoteCard,
    NoteTuning,
    BoardUpgrade
  };
  Kind kind = Kind::Instrument;
  InstrumentType instrument = InstrumentType::Piano;
  PatternType pattern = PatternType::Single;
  NoteEffectType effect = NoteEffectType::Echo;
  BoardUpgradeType boardUpgrade = BoardUpgradeType::ExtraBeat;
  NoteCard noteCard;  // exact pitch offered by a NoteCard slot
  int cost = 0;
  bool sold = false;
};

struct ShopState {
  std::vector<ShopOffer> offers;  // five services, always Extra Measure, plus special upgrades
  int rerollCost = 1;
};

struct AuditionState {
  int targetMidi = 69;
  std::array<int, 4> choiceMidis{};  // shuffled, same octave
  int correctIndex = 0;
  int replaysLeft = 3;
  bool answered = false;
  bool correct = false;
};

struct RunState {
  std::uint64_t seed = 0;
  std::mt19937_64 rng;
  std::vector<NoteCard> deck;
  int money = kStartingMoney;
  std::vector<InstrumentType> instruments;             // up to kInstrumentSlots
  std::array<int, kPatternTypeCount> patternLevels{};  // all start at 1
  BoardConfig boardConfig;                             // persists, upgradeable
  std::array<bool, kBoardUpgradeCount> boardUpgrades{};
  int ante = 1;                                        // 1..kAnteCount
  BlindType blindType = BlindType::Small;
  std::vector<BossRuleType> usedBossRules;
  std::set<PatternType> seenPatterns;                  // first-time teaching
  int nextCardId = 1;
  int lastSongMapIndex = -1;
};

struct PerformResult {
  ScoreBreakdown breakdown;
  BoardAnalysis analysis;
  bool cleared = false;
  // Patterns scored for the first time this run, with explanations.
  std::vector<std::string> firstTimeExplanations;
};

// A fully scored candidate for the rest of this Turn. `placements` includes
// any Notes already staged, followed by the suggested additions. The solver
// only knows the cards currently in Hand: it makes no promises about future
// draws, but it does evaluate every practical branch of this Hand against the
// real scoring engine.
struct BoardPlan {
  std::vector<Placement> placements;
  ScoreBreakdown breakdown;
  long long scoreGain = 0;
  int songMapSteps = 0;
  std::string summary;
};

class Game {
 public:
  explicit Game(std::uint64_t seed);

  RunState run;
  BlindState blind;
  ShopState shop;
  AuditionState audition;

  // --- Blind flow ---
  void startBlind();
  bool isFinalBlind() const;  // Ante 3 Boss Blind

  // Board (committed placements) plus optional staged placements as scoring
  // columns, with THE MUTE flags applied. Used for the live preview too.
  BoardColumns boardColumns(const std::vector<Placement>& staged = {}) const;

  // Validates a prospective Hand: 1..maxPlacements placements, each card used
  // once (twice with Echo), columns in range, stacks within kMaxStackHeight.
  bool validatePlacements(const std::vector<Placement>& staged,
                          std::string* error) const;

  // Commits one placement turn: moves cards onto the Board, consumes a Hand,
  // refills the hand. Returns false (untouched) when validation fails.
  bool commitHand(const std::vector<Placement>& staged);

  bool performDiscard(const std::vector<int>& handIndices);

  // The single scoring event of the Blind: analyzes and scores the Board.
  PerformResult performBlind();

  // Awards blind + unused-Turn money. Call once after a cleared blind.
  void grantBlindReward();

  // Advances to the next blind. Returns false when the run has been won.
  bool advanceBlind();

  // --- Audition ---
  void generateAudition();
  void answerAudition(int choiceIndex);  // 0..3; adds the card when correct

  // --- Shop ---
  void generateShop();
  void rerollShop();  // rerolls unsold offers, deducts and escalates cost
  bool canAfford(int cost) const { return run.money >= cost; }

  // Instrument purchase. replaceSlot -1 appends into a free slot; otherwise
  // replaces that slot. The caller checks fullness and asks the player first.
  void buyInstrument(int offerIndex, int replaceSlot);
  void buyPatternUpgrade(int offerIndex);
  // Applies the offered Note Effect to the deck card with this id.
  void buyNoteEffect(int offerIndex, int cardId);
  void buyNoteCard(int offerIndex);  // adds the exact offered card to the Deck
  // Tunes the deck card with this id: +kNoteTuningBonus base Points.
  void buyNoteTuning(int offerIndex, int cardId);
  void buyBoardUpgrade(int offerIndex);

  // Deck cards eligible for a Note Effect (no existing effect).
  std::vector<const NoteCard*> effectFreeCards() const;

  // Hint: the strongest chord placeable from the current hand onto one beat.
  // Returns hand indices (empty if the hand is empty).
  std::vector<int> bestChordHint(PatternType* outType, int* outRootPc) const;

  // Search the legal placements for the current Hand and return the highest
  // scoring Turn plans. This is a bounded beam search: every one-note branch
  // is considered, then only the strongest partial boards are expanded. That
  // keeps the advice instant even on a 16-beat Board while scoring candidates
  // with the exact same code used by Perform.
  std::vector<BoardPlan> bestTurnPlans(
      const std::vector<Placement>& staged = {}, int maxPlans = 3) const;

  // Teaching hints: what is achievable, never the full answer.
  struct BoardHint {
    // Strongest chord hiding in the hand (never reveals the card list).
    PatternType handType = PatternType::Single;
    int handRoot = -1;
    int handNotes = 0;        // number of cards it would use
    int handLowestMidi = -1;  // one note, revealed only at the deepest tier
    // An existing beat whose chord one right card would upgrade.
    bool chordUpgrade = false;
    int upgradeColumn = -1;
    PatternType upgradeFrom = PatternType::Single;
    PatternType upgradeTo = PatternType::Single;
    // A beat where one single note would strengthen the melody line.
    bool melodyExtend = false;
    int melodyColumn = -1;
    // A playable next chord in the familiar I-V-vi-IV loop. The beat index
    // runs through measure boundaries, so a second measure feels like a
    // continuation rather than a fresh blank bar.
    bool familiarProgression = false;
    int progressionColumn = -1;
    int progressionRoot = -1;
    PatternType progressionType = PatternType::MajorTriad;
    // Cards to put on the marked beat now, and target tones still absent from
    // the hand. These make the map actionable rather than merely descriptive.
    std::vector<int> progressionCards;
    std::vector<int> progressionMissingPcs;
  };
  BoardHint boardHints(const std::vector<Placement>& staged) const;

 private:
  void drawToHandSize();
  ShopOffer randomOffer(ShopOffer::Kind kind);
  std::vector<BoardUpgradeType> unownedBoardUpgrades() const;
};

}  // namespace notehand

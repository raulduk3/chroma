// Tests for the pure game core. Must not initialize ncurses or audio.

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../src/content.hpp"
#include "../src/game.hpp"
#include "../src/music.hpp"
#include "../src/theme.hpp"

using namespace notehand;

namespace {

int g_checks = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    ++g_checks;                                                            \
    if (!(cond)) {                                                         \
      std::fprintf(stderr, "FAILED: %s at %s:%d\n", #cond, __FILE__,       \
                   __LINE__);                                              \
      std::abort();                                                        \
    }                                                                      \
  } while (0)

// Convenience note constants (MIDI numbers, C4 = 60).
constexpr int G2 = 43, C2 = 36, E2 = 40, C3 = 48, D3 = 50, Ds3 = 51, E3 = 52,
              F3 = 53, G3 = 55, Gs3 = 56, A3 = 57, As3 = 58, B3 = 59, C4 = 60,
              D4 = 62, Ds4 = 63, E4 = 64, F4 = 65, Fs4 = 66, G4 = 67, Gs4 = 68,
              A4 = 69, As4 = 70, B4 = 71, Cs4 = 61, C5 = 72, D5 = 74, E5 = 76, F5 = 77,
              G5 = 79;

BoardNote note(int midi, std::optional<NoteEffectType> effect = std::nullopt,
               bool muted = false) {
  BoardNote n;
  n.cardId = midi;
  n.midi = midi;
  n.pitchClass = ((midi % 12) + 12) % 12;
  n.effect = effect;
  n.muted = muted;
  return n;
}

std::vector<BoardNote> col(const std::vector<int>& midis) {
  std::vector<BoardNote> stack;
  for (int m : midis) stack.push_back(note(m));
  return stack;
}

// Board from per-column MIDI lists; {} means a rest.
BoardColumns board(const std::vector<std::vector<int>>& columns) {
  BoardColumns b;
  for (const auto& c : columns) b.push_back(col(c));
  return b;
}

ScoreBreakdown score(const BoardColumns& columns,
                     std::vector<InstrumentType> instruments = {},
                     BossRuleType boss = BossRuleType::None,
                     std::vector<int> levels = {},
                     BoardConfig config = BoardConfig{}) {
  BoardScoreContext ctx;
  ctx.columns = columns;
  ctx.analysis = analyzeBoard(columns);
  ctx.config = config;
  ctx.patternLevels =
      levels.empty() ? std::vector<int>(kPatternTypeCount, 1) : levels;
  ctx.instruments = std::move(instruments);
  ctx.bossRule = boss;
  return scoreBoard(ctx);
}

PatternType columnType(const BoardColumns& columns, int t = 0) {
  auto analysis = analyzeBoard(columns);
  CHECK(analysis.vertical[t].has_value());
  return analysis.vertical[t]->type;
}

int columnRoot(const BoardColumns& columns, int t = 0) {
  auto analysis = analyzeBoard(columns);
  CHECK(analysis.vertical[t].has_value());
  return analysis.vertical[t]->rootPc;
}

// --- 1. MIDI and frequency conversion ---------------------------------------

void testFrequency() {
  CHECK(std::abs(midiToFrequency(69) - 440.0) < 1e-9);        // A4
  CHECK(std::abs(midiToFrequency(60) - 261.6255653) < 1e-4);  // C4
  CHECK(std::abs(midiToFrequency(81) - 880.0) < 1e-9);        // A5
  NoteCard a4{1, 9, 4, std::nullopt};
  CHECK(a4.midi() == 69);
  CHECK(noteName(61) == "C#4");
  CHECK(noteName(36) == "C2");
}

// --- 2. Vertical chord recognition (all families, data driven) --------------

void testVerticalChords() {
  // Triads.
  CHECK(columnType(board({{C4, E4, G4}})) == PatternType::MajorTriad);
  CHECK(columnRoot(board({{C4, E4, G4}})) == 0);
  CHECK(columnType(board({{E3, G3, C4}})) == PatternType::MajorTriad);  // inv
  CHECK(columnType(board({{C4, Ds4, G4}})) == PatternType::MinorTriad);
  CHECK(columnType(board({{B3, D4, F4}})) == PatternType::DiminishedTriad);
  CHECK(columnType(board({{C4, E4, Gs4}})) == PatternType::AugmentedTriad);
  CHECK(columnType(board({{C4, D4, G4}})) == PatternType::Sus2Triad);
  // C F G reads as C sus4 (bass note), not F sus2.
  CHECK(columnType(board({{C4, F4, G4}})) == PatternType::Sus4Triad);
  CHECK(columnRoot(board({{C4, F4, G4}})) == 0);

  // Sixths and sevenths (shared sets resolve toward the bass).
  CHECK(columnType(board({{C4, E4, G4, A4}})) == PatternType::MajorSixth);
  CHECK(columnType(board({{A3, C4, E4, G4}})) == PatternType::MinorSeventh);
  CHECK(columnRoot(board({{A3, C4, E4, G4}})) == 9);
  CHECK(columnType(board({{C4, Ds4, G4, A4}})) == PatternType::MinorSixth);
  CHECK(columnType(board({{C4, E4, G4, B4}})) == PatternType::MajorSeventh);
  CHECK(columnType(board({{G3, B3, D4, F4}})) == PatternType::DominantSeventh);
  CHECK(columnType(board({{C4, Ds4, Fs4, A4}})) ==
        PatternType::DiminishedSeventh);
  CHECK(columnType(board({{B3, D4, F4, A4}})) ==
        PatternType::HalfDiminishedSeventh);
  CHECK(columnType(board({{C4, Ds4, G4, B4}})) ==
        PatternType::MinorMajorSeventh);

  // Ninths, elevenths, thirteenths.
  CHECK(columnType(board({{C3, D3, E3, G3, B3}})) == PatternType::MajorNinth);
  CHECK(columnType(board({{C3, D3, Ds3, G3, As3}})) == PatternType::MinorNinth);
  CHECK(columnType(board({{C3, D3, E3, G3, As3}})) ==
        PatternType::DominantNinth);
  CHECK(columnType(board({{C3, D3, E3, F3, G3, As3}})) ==
        PatternType::DominantEleventh);
  CHECK(columnType(board({{C3, D3, E3, F3, G3, A3, As3}})) ==
        PatternType::DominantThirteenth);

  // Compressed values follow unique harmonic roles.
  CHECK(patternDefinition(PatternType::MajorTriad).basePoints == 15);
  CHECK(patternDefinition(PatternType::DominantSeventh).basePoints == 20);
  CHECK(patternDefinition(PatternType::DominantNinth).basePoints == 25);
  CHECK(patternDefinition(PatternType::DominantEleventh).basePoints == 30);
  CHECK(patternDefinition(PatternType::DominantThirteenth).basePoints == 35);
  // All base Mult is 1: big numbers come from the run build.
  for (int i = 0; i < kPatternTypeCount; ++i)
    CHECK(patternDefinition(static_cast<PatternType>(i)).baseMult == 1);
}

// --- 3. Two-note patterns ---------------------------------------------------

void testTwoNotePatterns() {
  CHECK(columnType(board({{C4, C4}})) == PatternType::Unison);
  CHECK(columnType(board({{C3, C4}})) == PatternType::Octave);
  CHECK(columnType(board({{C4, G4}})) == PatternType::PerfectFifth);
  CHECK(columnType(board({{G3, C4}})) == PatternType::PerfectFifth);  // pc based
  CHECK(columnType(board({{C4, E4}})) == PatternType::Interval);
  CHECK(columnType(board({{C4}})) == PatternType::Single);
}

// --- 4. Stacks reduce to pitch classes; no subset explosion -----------------

void testStackReduction() {
  // Eight cards, four pitch classes: exactly ONE dominant seventh event.
  BoardColumns b = board({{G2, B3, D4, F4, G4, B4, D5, F5}});
  auto analysis = analyzeBoard(b);
  CHECK(analysis.vertical.size() == 1);
  CHECK(analysis.vertical[0]->type == PatternType::DominantSeventh);
  CHECK(analysis.vertical[0]->rootPc == 7);
  CHECK(analysis.vertical[0]->scoringIdx.size() == 8);
  CHECK(analysis.horizontal.empty());
  auto bd = score(b);
  // 20 base + range: F5(77) - G2(43) = 34 semitones -> +4. Mult stays 1.
  CHECK(bd.points == 20 + 4);
  CHECK(bd.mult == 1);
  CHECK(bd.total == 24);

  // Four octaves of C are an Octave, not a four-note chord.
  CHECK(columnType(board({{C2, C3, C4, C5}})) == PatternType::Octave);
  auto oct = score(board({{C2, C3, C4, C5}}));
  CHECK(oct.points == 10 + 6);  // 36 semitone span -> +6

  // A pitch class outside the chord is spent without scoring - and here it
  // even clashes (F# a semitone under G): -5 Points. Ugly stacking hurts.
  auto extra = analyzeBoard(board({{C4, E4, G4, Fs4}}));
  CHECK(extra.vertical[0]->type == PatternType::MajorTriad);
  CHECK(extra.vertical[0]->scoringIdx.size() == 3);
  CHECK(score(board({{C4, E4, G4, Fs4}})).points == 15 - 5);
  CHECK(score(board({{C4, E4, G4, Fs4}})).scoringNotes == 3);
}

// --- 5. Range and voicing ---------------------------------------------------

void testRange() {
  CHECK(rangeBonusPoints(7) == 0);
  CHECK(rangeBonusPoints(12) == 2);
  CHECK(rangeBonusPoints(24) == 4);
  CHECK(rangeBonusPoints(36) == 6);
  CHECK(rangeBonusPoints(48) == 8);
  // Close voicing: C4 E4 G4 spans 7 semitones -> no bonus.
  CHECK(score(board({{C4, E4, G4}})).points == 15);
  // Wide voicing: C2 E3 G4 spans 31 semitones -> +4 Points, same chord.
  CHECK(columnType(board({{C2, E3, G4}})) == PatternType::MajorTriad);
  CHECK(score(board({{C2, E3, G4}})).points == 15 + 4);
}

// --- 6. Horizontal patterns -------------------------------------------------

void testHorizontal() {
  // Sequential single notes: a Major Arpeggio; the consumed lone Singles do
  // not also score vertically (no melody double-dipping).
  auto analysis = analyzeBoard(board({{C4}, {E4}, {G4}}));
  CHECK(analysis.horizontal.size() == 1);
  CHECK(analysis.horizontal[0].type == PatternType::MajorArpeggio);
  CHECK(analysis.horizontal[0].rootPc == 0);
  CHECK(!analysis.vertical[0] && !analysis.vertical[1] &&
        !analysis.vertical[2]);
  auto bd = score(board({{C4}, {E4}, {G4}}));
  CHECK(bd.points == 15 && bd.mult == 1 && bd.total == 15);
  CHECK(bd.scoringNotes == 3);

  // Minor arpeggio.
  auto minor = analyzeBoard(board({{A3}, {C4}, {E4}}));
  CHECK(minor.horizontal.size() == 1);
  CHECK(minor.horizontal[0].type == PatternType::MinorArpeggio);
  CHECK(minor.horizontal[0].rootPc == 9);

  // The melody line is the TOP note of each occupied position, so a chord
  // column participates through its highest note. The chord still scores.
  auto mixed = analyzeBoard(board({{C4, E4, G4}, {C4}, {E4}, {C4}}));
  CHECK(mixed.horizontal.size() == 1);
  CHECK(mixed.horizontal[0].type == PatternType::MajorArpeggio);
  CHECK(mixed.vertical[0].has_value());   // the chord keeps its event
  CHECK(!mixed.vertical[1].has_value());  // consumed lone singles do not
  auto bdMixed = score(board({{C4, E4, G4}, {C4}, {E4}, {C4}}));
  // C Major 15 + 4-note arpeggio (15 + 5 length) + Arrangement bonus 10
  // (harmony AND melody together earn +10 Points +1 Mult).
  CHECK(bdMixed.points == 35 + 10 && bdMixed.mult == 2);

  // Scale Run: stepwise, one direction, length >= 3; one greedy event with a
  // length bonus capped at five notes.
  auto run = analyzeBoard(board({{C4}, {D4}, {E4}, {F4}, {G4}}));
  CHECK(run.horizontal.size() == 1);
  CHECK(run.horizontal[0].type == PatternType::ScaleRun);
  auto bdRun = score(board({{C4}, {D4}, {E4}, {F4}, {G4}}));
  CHECK(bdRun.points == 10 + 10);  // base 10 + (5-3)*5

  // Descending runs count too.
  CHECK(analyzeBoard(board({{G4}, {F4}, {E4}, {D4}})).horizontal.size() == 1);
  // Direction changes break runs.
  CHECK(analyzeBoard(board({{C4}, {D4}, {C4}})).horizontal.empty());
  // Rests break melodic segments.
  CHECK(analyzeBoard(board({{C4}, {}, {E4}, {G4}})).horizontal.empty());
  // A long arpeggio is ONE event, not several overlapping ones.
  auto looped = analyzeBoard(board({{C4}, {E4}, {G4}, {C5}, {E5}, {G5}}));
  CHECK(looped.horizontal.size() == 1);
  // Two-note sequences are nothing horizontally; the singles score normally.
  CHECK(analyzeBoard(board({{C4}, {E4}})).horizontal.empty());
  CHECK(score(board({{C4}, {E4}})).points == 10);
}

// --- 7. Chord spam stays flat -----------------------------------------------

void testChordSpam() {
  // Four identical Major Triads: Points add, Mult stays 1. No multiplier
  // spam without explicit build support.
  auto bd = score(board({{C4, E4, G4}, {C4, E4, G4}, {C4, E4, G4},
                         {C4, E4, G4}}));
  CHECK(bd.points == 4 * 15);
  CHECK(bd.mult == 1);
  CHECK(bd.total == 60);
  // The flat melody (G4 G4 G4 G4) is not an arpeggio or run.
  CHECK(analyzeBoard(board({{C4, E4, G4}, {C4, E4, G4}, {C4, E4, G4},
                            {C4, E4, G4}}))
            .horizontal.empty());
}

// --- 8. Boss rules ----------------------------------------------------------

void testBossRules() {
  // THE CHOIR: beats with one distinct pitch class score zero.
  auto choir = score(board({{C4, C5}, {C4, E4}}), {}, BossRuleType::TheChoir);
  CHECK(choir.points == 5 && choir.mult == 1);  // only the Interval scores
  auto normal = score(board({{C4, C5}, {C4, E4}}));
  CHECK(normal.points == (10 + 2) + 5);  // Octave with range + Interval

  // THE TRIO: placement cap of three, enforced by the game.
  BlindState trio;
  trio.bossRule = BossRuleType::TheTrio;
  CHECK(trio.maxPlacements() == 3);
  BlindState plain;
  CHECK(plain.maxPlacements() == 5);

  // THE MUTE: muted notes trigger no effects but still form patterns.
  BoardColumns muted = {{note(C4, NoteEffectType::ChordBonus, true), note(E4),
                         note(G4)}};
  auto bd = score(muted, {}, BossRuleType::TheMute);
  CHECK(analyzeBoard(muted).vertical[0]->type == PatternType::MajorTriad);
  CHECK(bd.points == 15);  // no Chord Bonus from the muted card
}

// --- 9. Note Effects --------------------------------------------------------

void testNoteEffects() {
  // Chord: +15 Points when scoring in a chord.
  BoardColumns chord = {{note(C4, NoteEffectType::ChordBonus), note(E4),
                         note(G4)}};
  CHECK(score(chord).points == 15 + 15);
  // Not in a non-chord pattern.
  BoardColumns pair = {{note(C4, NoteEffectType::ChordBonus), note(E4)}};
  CHECK(score(pair).points == 5);

  // Root: +10 Points when this card is the lowest note of a chord.
  BoardColumns root = {{note(C4, NoteEffectType::RootBonus), note(E4),
                        note(G4)}};
  CHECK(score(root).points == 15 + 10);
  BoardColumns notRoot = {{note(C4), note(E4, NoteEffectType::RootBonus),
                           note(G4)}};
  CHECK(score(notRoot).points == 15);

  // Solo: +4 Mult when alone on its beat.
  BoardColumns solo = {{note(C4, NoteEffectType::SoloBonus)}};
  auto bdSolo = score(solo);
  CHECK(bdSolo.points == 5 && bdSolo.mult == 5 && bdSolo.total == 25);
  BoardColumns notSolo = {{note(C4, NoteEffectType::SoloBonus), note(E4)}};
  CHECK(score(notSolo).mult == 1);

  // Arpeggio: +2 Mult as a melody note of a horizontal pattern.
  BoardColumns arp = {{note(C4, NoteEffectType::ArpeggioBonus)},
                      {note(E4)},
                      {note(G4)}};
  auto bdArp = score(arp);
  CHECK(bdArp.points == 15 && bdArp.mult == 3 && bdArp.total == 45);
}

// --- 10. Instruments --------------------------------------------------------

void testInstruments() {
  BoardColumns triad = board({{C4, E4, G4}});
  BoardColumns dom7 = board({{G3, B3, D4, F4}});
  BoardColumns arpeggio = board({{C4}, {E4}, {G4}});
  BoardColumns interval = board({{C4, E4}});

  // Piano: +4 Mult on Major/Minor quality chords, not dominants.
  auto piano = score(triad, {InstrumentType::Piano});
  CHECK(piano.mult == 5 && piano.total == 15 * 5);
  CHECK(score(dom7, {InstrumentType::Piano}).mult == 1);

  // Harp: +4 Mult per arpeggio / scale run.
  auto harp = score(arpeggio, {InstrumentType::Harp});
  CHECK(harp.points == 15 && harp.mult == 5 && harp.total == 75);

  // Upright Bass: +10 Points for the lowest note of each chord.
  CHECK(score(triad, {InstrumentType::UprightBass}).points == 25);
  CHECK(score(interval, {InstrumentType::UprightBass}).points == 5);

  // Organ: beats holding 6+ Note Cards multiply Mult by 2.
  BoardColumns organ = board({{C4, E4, G4, C5, E5, G5}});
  auto bdOrgan = score(organ, {InstrumentType::Organ});
  CHECK(bdOrgan.points == 15 + 2);  // 19 semitone span -> +2
  CHECK(bdOrgan.mult == 2);
  CHECK(score(triad, {InstrumentType::Organ}).mult == 1);

  // Minimalist: +8 Mult on patterns using 2 or fewer note cards.
  auto minimal = score(interval, {InstrumentType::Minimalist});
  CHECK(minimal.points == 5 && minimal.mult == 9);
  CHECK(score(triad, {InstrumentType::Minimalist}).mult == 1);

  // Octaver: +5 Points per doubled chord tone.
  BoardColumns doubled = board({{C4, E4, G4, C5}});
  auto bdOct = score(doubled, {InstrumentType::Octaver});
  CHECK(bdOct.points == 15 + 2 + 5);  // range +2 (12 span), one double

  // Grand Piano: chords spanning 2+ octaves gain +6 Mult.
  BoardColumns wide = board({{C2, E3, G4}});
  auto bdWide = score(wide, {InstrumentType::GrandPiano});
  CHECK(bdWide.points == 19 && bdWide.mult == 7);
  CHECK(score(triad, {InstrumentType::GrandPiano}).mult == 1);

  // Looper: the first measure is evaluated again.
  auto looper = score(triad, {InstrumentType::Looper});
  CHECK(looper.points == 30 && looper.mult == 1);
  // Second-measure events are not looped (4/4, 2 measures: column 5).
  BoardConfig twoMeasures{2, 4, 1};
  BoardColumns spread(8);
  spread[0] = col({C4, E4, G4});
  spread[5] = col({C4, E4, G4});
  auto bdSpread = score(spread, {InstrumentType::Looper}, BossRuleType::None,
                        {}, twoMeasures);
  CHECK(bdSpread.points == 15 + 15 + 15);  // measure 1 chord counted twice

  // Instruments stack; duplicates allowed.
  auto twoPianos = score(triad,
                         {InstrumentType::Piano, InstrumentType::Piano});
  CHECK(twoPianos.mult == 9);
}

// --- 11. Pattern levels -----------------------------------------------------

void testPatternLevels() {
  CHECK(patternPointsAtLevel(PatternType::MajorTriad, 1) == 15);
  CHECK(patternMultAtLevel(PatternType::MajorTriad, 1) == 1);
  CHECK(patternPointsAtLevel(PatternType::MajorTriad, 3) == 25);
  CHECK(patternMultAtLevel(PatternType::MajorTriad, 3) == 3);

  std::vector<int> levels(kPatternTypeCount, 1);
  levels[static_cast<int>(PatternType::MajorTriad)] = 2;
  auto bd = score(board({{C4, E4, G4}}), {}, BossRuleType::None, levels);
  CHECK(bd.points == 20 && bd.mult == 2 && bd.total == 40);

  // An upgraded Triad outperforms an unupgraded Ninth (specialization wins).
  std::vector<int> lv5(kPatternTypeCount, 1);
  lv5[static_cast<int>(PatternType::MajorTriad)] = 5;
  auto triadLv5 = score(board({{C4, E4, G4}}), {}, BossRuleType::None, lv5);
  auto ninthLv1 = score(board({{C3, D3, E3, G3, B3}}));
  CHECK(triadLv5.total > ninthLv1.total);

  Game game(3);
  game.generateShop();
  game.shop.offers[1] = ShopOffer{ShopOffer::Kind::PatternUpgrade,
                                  InstrumentType::Piano,
                                  PatternType::Octave,
                                  NoteEffectType::Echo,
                                  BoardUpgradeType::ExtraBeat,
                                  NoteCard{}, kPatternUpgradeCost, false};
  int money = game.run.money;
  game.buyPatternUpgrade(1);
  CHECK(game.run.patternLevels[static_cast<int>(PatternType::Octave)] == 2);
  CHECK(game.run.money == money - kPatternUpgradeCost);
  CHECK(game.shop.offers[1].sold);
}

// --- 12. Placement rules ----------------------------------------------------

void testPlacement() {
  Game game(7);
  game.run.ante = 2;  // full Rack: Ante 1 shrinks its intro Blinds
  // Placement mechanics need plenty of cards; the starter deck is a single
  // octave, so pad it out like a grown mid-run deck.
  for (int octave = 2; octave <= 4; ++octave)
    for (int pc = 0; pc < 12; ++pc)
      game.run.deck.push_back(
          {game.run.nextCardId++, pc, octave, std::nullopt});
  game.startBlind();
  CHECK(game.blind.board.size() == 4);  // 4/4, one measure
  CHECK(game.blind.turnsLeft == kTurnsPerBlind);

  // Basic commit: three notes onto beat 1, hand refills, one Turn consumed.
  game.blind.hand[0] = NoteCard{900, 0, 4, std::nullopt};  // C4
  game.blind.hand[1] = NoteCard{901, 4, 4, std::nullopt};  // E4
  game.blind.hand[2] = NoteCard{902, 7, 4, std::nullopt};  // G4
  CHECK(game.commitHand({{0, 0}, {1, 0}, {2, 0}}));
  CHECK(game.blind.board[0].size() == 3);
  CHECK(game.blind.hand.size() == kHandSize);
  CHECK(game.blind.turnsLeft == kTurnsPerBlind - 1);
  for (const auto& c : game.blind.hand)
    CHECK(c.id != 900 && c.id != 901 && c.id != 902);

  // A card without Echo cannot be placed twice; an Echo card can.
  std::string err;
  CHECK(!game.validatePlacements({{0, 1}, {0, 2}}, &err));
  game.blind.hand[0].effect = NoteEffectType::Echo;
  CHECK(game.validatePlacements({{0, 1}, {0, 2}}, &err));
  CHECK(!game.validatePlacements({{0, 1}, {0, 2}, {0, 3}}, &err));

  // Placement count limits.
  CHECK(!game.validatePlacements({}, &err));
  CHECK(!game.validatePlacements(
      {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}}, &err));
  game.blind.bossRule = BossRuleType::TheTrio;
  CHECK(!game.validatePlacements({{0, 0}, {1, 0}, {2, 0}, {3, 0}}, &err));
  CHECK(game.validatePlacements({{0, 0}, {1, 0}, {2, 0}}, &err));
  game.blind.bossRule = BossRuleType::None;

  // Stack height cap: 9 notes per position.
  CHECK(game.commitHand({{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 1}}));
  CHECK(game.commitHand({{0, 1}, {1, 1}, {2, 1}, {3, 1}}));
  CHECK(game.blind.board[1].size() == 9);
  CHECK(!game.validatePlacements({{0, 1}}, &err));  // full beat rejected
  CHECK(game.validatePlacements({{0, 2}}, &err));

  // Discards replace cards without touching the Board.
  int discardsBefore = game.blind.discardsLeft;
  auto firstId = game.blind.hand[0].id;
  CHECK(game.performDiscard({0, 1}));
  CHECK(game.blind.discardsLeft == discardsBefore - 1);
  CHECK(game.blind.hand.size() == kHandSize);
  CHECK(game.blind.hand[0].id != firstId);

  // Perform scores the whole Board once.
  auto result = game.performBlind();
  CHECK(game.blind.performed);
  CHECK(game.blind.score == result.breakdown.total);
  CHECK(result.breakdown.total > 0);
}

// --- 13. Board configuration and upgrades -----------------------------------

void testBoardConfig() {
  BoardConfig cfg;
  CHECK(cfg.positions() == 4);
  cfg.measures = 2;
  CHECK(cfg.positions() == 8);
  cfg.subdivisions = 2;
  CHECK(cfg.positions() == 16);
  cfg = BoardConfig{1, 3, 1};  // 3/4 support
  CHECK(cfg.positions() == 3);

  // Extra beats are bought ONE at a time (odd meters welcome).
  cfg = BoardConfig{};
  cfg.extraBeats = 1;
  CHECK(cfg.totalBeats() == 5 && cfg.positions() == 5);  // 5/4!
  cfg.subdivisions = 2;
  CHECK(cfg.positions() == 10);

  Game game(11);
  game.run.ante = 2;  // full Rack: Ante 1 shrinks its intro Blinds
  game.run.money = 99;
  game.generateShop();
  // Every shop stocks the Extra Beat shelf (while the Board can grow) plus
  // the one-time Double Time slot.
  CHECK(game.shop.offers.size() == 7);
  CHECK(game.shop.offers[3].kind == ShopOffer::Kind::NoteCard);
  CHECK(game.shop.offers[4].kind == ShopOffer::Kind::NoteTuning);
  CHECK(game.shop.offers[5].kind == ShopOffer::Kind::BoardUpgrade);
  CHECK(game.shop.offers[5].boardUpgrade == BoardUpgradeType::ExtraBeat);
  // The market drifts, but never below $2 and never free.
  CHECK(game.shop.offers[5].cost >= 2);
  CHECK(game.shop.offers[6].kind == ShopOffer::Kind::BoardUpgrade);
  CHECK(game.shop.offers[6].boardUpgrade == BoardUpgradeType::DoubleTime);
  game.buyBoardUpgrade(5);
  CHECK(game.run.boardConfig.extraBeats == 1);
  CHECK(game.run.boardConfig.measures == 1);  // still one measure of 4/4 + 1
  game.startBlind();
  CHECK(game.blind.board.size() == 5);  // a 5/4 board

  // Escalation: the shelf price grows with beats owned (before drift).
  game.generateShop();
  CHECK(game.shop.offers[5].cost >= kExtraBeatBaseCost + 1 - 1);
  game.buyBoardUpgrade(6);  // Double Time
  CHECK(game.run.boardConfig.subdivisions == 2);
  game.startBlind();
  CHECK(game.blind.board.size() == 10);

  // Buy beats to the cap: the shelf then disappears.
  game.run.money = 99;
  while (game.run.boardConfig.totalBeats() < kMaxTotalBeats) {
    game.generateShop();
    CHECK(game.shop.offers[5].boardUpgrade == BoardUpgradeType::ExtraBeat);
    game.buyBoardUpgrade(5);
  }
  CHECK(game.run.boardConfig.totalBeats() == kMaxTotalBeats);
  game.startBlind();
  CHECK(game.blind.board.size() == kMaxTotalBeats * 2);  // with Double Time
  game.generateShop();
  for (const auto& offer : game.shop.offers)
    CHECK(!(offer.kind == ShopOffer::Kind::BoardUpgrade &&
            offer.boardUpgrade == BoardUpgradeType::ExtraBeat));
  int moneyAtCap = game.run.money;
  ShopOffer capped;
  capped.kind = ShopOffer::Kind::BoardUpgrade;
  capped.boardUpgrade = BoardUpgradeType::ExtraBeat;
  capped.cost = 4;
  game.shop.offers.push_back(capped);
  game.buyBoardUpgrade(static_cast<int>(game.shop.offers.size()) - 1);
  CHECK(game.run.boardConfig.totalBeats() == kMaxTotalBeats);
  CHECK(game.run.money == moneyAtCap);  // capped: purchase refused

  // The Note Card slot sells an exact chromatic pitch into the Deck.
  game.run.money = 20;
  game.shop.offers[3] = ShopOffer{ShopOffer::Kind::NoteCard,
                                  InstrumentType::Piano, PatternType::Single,
                                  NoteEffectType::Echo,
                                  BoardUpgradeType::ExtraBeat,
                                  NoteCard{0, 3, 4, std::nullopt},  // D#4
                                  kNoteCardCost, false};
  size_t deckBefore = game.run.deck.size();
  game.buyNoteCard(3);
  CHECK(game.run.deck.size() == deckBefore + 1);
  CHECK(game.run.deck.back().pitchClass == 3);   // a sharp joins the deck
  CHECK(game.run.deck.back().midi() == 63);      // D#4
  CHECK(game.run.deck.back().id > 0);
  CHECK(game.run.money == 20 - kNoteCardCost);
  CHECK(game.shop.offers[3].sold);
}

// --- 14. Blind targets and economy ------------------------------------------

void testBlindFlow() {
  // Ante 1 is the on-ramp: tiny Racks, tiny targets.
  // The Order alone exactly clears the first Small and falls just short
  // after that - the booster is a floor, never the win.
  CHECK(blindTarget(1, BlindType::Small) == 40);
  CHECK(blindTarget(1, BlindType::Big) == 90);
  CHECK(blindTarget(1, BlindType::Boss) == 175);
  CHECK(blindTarget(2, BlindType::Small) == 160);
  CHECK(blindTarget(2, BlindType::Big) == 240);
  CHECK(blindTarget(2, BlindType::Boss) == 360);
  // Ante 3 demands a scaling build: the "end huge" leg of the curve.
  CHECK(blindTarget(3, BlindType::Small) == 400);
  CHECK(blindTarget(3, BlindType::Big) == 600);
  CHECK(blindTarget(3, BlindType::Boss) == 900);

  Game game(99);
  CHECK(game.run.money == kStartingMoney);
  game.startBlind();
  // The Ante 1 Small Blind is the game in miniature: one socket, one blend.
  CHECK(game.blind.songMap.size() == 1);
  CHECK(game.blind.board.size() == 1);
  const std::string firstMap = game.blind.songMapName;
  CHECK(firstMap == "OPEN ROAD");
  game.blind.turnsLeft = 2;
  int money = game.run.money;
  game.grantBlindReward();
  CHECK(game.run.money == money + blindReward(BlindType::Small) + 2);

  CHECK(game.run.blindType == BlindType::Small);
  CHECK(game.advanceBlind() && game.run.blindType == BlindType::Big);
  game.startBlind();
  // The Ante 1 Big Blind introduces sequence: two sockets, two blends.
  CHECK(game.blind.songMap.size() == 2);
  CHECK(game.blind.board.size() == 2);
  CHECK(game.blind.songMapName != firstMap);  // map changes every Blind
  CHECK(game.advanceBlind() && game.run.blindType == BlindType::Boss);
  CHECK(game.advanceBlind() && game.run.ante == 2 &&
        game.run.blindType == BlindType::Small);
  game.run.ante = 3;
  game.run.blindType = BlindType::Boss;
  CHECK(!game.advanceBlind());  // run won

  // Audition adds the exact target card on a correct answer.
  Game aud(4242);
  aud.generateAudition();
  size_t deckBefore = aud.run.deck.size();
  aud.answerAudition(aud.audition.correctIndex);
  CHECK(aud.audition.correct);
  CHECK(aud.run.deck.size() == deckBefore + 1);
  CHECK(aud.run.deck.back().midi() == aud.audition.targetMidi);
  CHECK(aud.audition.targetMidi >= 60 && aud.audition.targetMidi <= 71);

  Game aud2(4243);
  aud2.generateAudition();
  deckBefore = aud2.run.deck.size();
  aud2.answerAudition((aud2.audition.correctIndex + 1) % 4);
  CHECK(!aud2.audition.correct);
  CHECK(aud2.run.deck.size() == deckBefore);

  // Shop reroll escalates and only replaces unsold offers.
  Game shopGame(777);
  shopGame.run.money = 20;
  shopGame.generateShop();
  shopGame.shop.offers[0].sold = true;
  auto keptInstrument = shopGame.shop.offers[0].instrument;
  shopGame.rerollShop();
  CHECK(shopGame.run.money == 19);
  CHECK(shopGame.shop.rerollCost == 2);
  CHECK(shopGame.shop.offers[0].sold &&
        shopGame.shop.offers[0].instrument == keptInstrument);

  // Instrument purchase and slot replacement.
  Game instGame(31337);
  instGame.run.money = 50;
  instGame.generateShop();
  instGame.shop.offers[0] =
      ShopOffer{ShopOffer::Kind::Instrument, InstrumentType::Harp,
                PatternType::Single, NoteEffectType::Echo,
                BoardUpgradeType::ExtraBeat, NoteCard{}, 5, false};
  instGame.buyInstrument(0, -1);
  CHECK(instGame.run.instruments.size() == 1 &&
        instGame.run.instruments[0] == InstrumentType::Harp);
  instGame.run.instruments = {InstrumentType::Piano, InstrumentType::Harp,
                              InstrumentType::UprightBass,
                              InstrumentType::Organ,
                              InstrumentType::Minimalist};
  instGame.shop.offers[0].sold = false;
  instGame.buyInstrument(0, 2);
  CHECK(instGame.run.instruments[2] == InstrumentType::Harp);

  // Note Effect service applies to an effect-free card only.
  Game fxGame(2020);
  fxGame.run.money = 10;
  fxGame.generateShop();
  fxGame.shop.offers[2] =
      ShopOffer{ShopOffer::Kind::NoteEffectService, InstrumentType::Harp,
                PatternType::Single, NoteEffectType::SoloBonus,
                BoardUpgradeType::ExtraBeat, NoteCard{},
                kNoteEffectServiceCost, false};
  int cardId = fxGame.run.deck[0].id;
  fxGame.buyNoteEffect(2, cardId);
  CHECK(fxGame.run.deck[0].effect == NoteEffectType::SoloBonus);
  CHECK(fxGame.run.money == 10 - kNoteEffectServiceCost);
  CHECK(fxGame.effectFreeCards().size() == fxGame.run.deck.size() - 1);
}

// --- 15. Determinism --------------------------------------------------------

void testDeterminism() {
  Game a(12345), b(12345);
  CHECK(a.run.deck.size() == 22 && b.run.deck.size() == 22);
  int sharpCards = 0;
  for (const auto& card : a.run.deck)
    if (card.pitchClass == 1 || card.pitchClass == 3 || card.pitchClass == 6 ||
        card.pitchClass == 8 || card.pitchClass == 10)
      ++sharpCards;
  CHECK(sharpCards == 5);  // the five in-between shades, one copy each
  // The distribution follows the color hierarchy and covers every dealt
  // Order with slack: primaries x3, other naturals x2, sharps x1.
  {
    std::array<int, 12> counts{};
    for (const auto& card : a.run.deck) counts[card.pitchClass]++;
    for (int pc : {0, 4, 7}) CHECK(counts[pc] == 3);      // Red Yellow Blue
    for (int pc : {2, 5, 9, 11}) CHECK(counts[pc] == 2);  // other naturals
    for (int pc : {1, 3, 6, 8, 10}) CHECK(counts[pc] == 1);
  }
  a.startBlind();
  b.startBlind();
  CHECK(a.blind.hand.size() == kHandSize);
  for (int i = 0; i < kHandSize; ++i)
    CHECK(a.blind.hand[i].midi() == b.blind.hand[i].midi());
  a.generateShop();
  b.generateShop();
  CHECK(a.shop.offers.size() == b.shop.offers.size());
  for (size_t i = 0; i < a.shop.offers.size(); ++i) {
    CHECK(a.shop.offers[i].kind == b.shop.offers[i].kind);
    CHECK(a.shop.offers[i].instrument == b.shop.offers[i].instrument);
    CHECK(a.shop.offers[i].pattern == b.shop.offers[i].pattern);
    CHECK(a.shop.offers[i].effect == b.shop.offers[i].effect);
  }
  a.generateAudition();
  b.generateAudition();
  CHECK(a.audition.targetMidi == b.audition.targetMidi);
  CHECK(a.audition.correctIndex == b.audition.correctIndex);

  Game c(54321);
  c.startBlind();
  bool identical = true;
  for (int i = 0; i < kHandSize; ++i)
    if (a.blind.hand[i].midi() != c.blind.hand[i].midi()) identical = false;
  CHECK(!identical);  // different seeds diverge (astronomically likely)
}

// --- 16. Full run wiring ----------------------------------------------------

void testFullRunWiring() {
  Game game(1);
  for (int blindCount = 0; blindCount < 9; ++blindCount) {
    game.startBlind();
    CHECK(game.blind.target == blindTarget(game.run.ante, game.blind.type));
    CHECK(game.blind.hand.size() == kHandSize);
    const bool intro =
        game.run.ante == 1 && game.blind.type != BlindType::Boss;
    const size_t introSockets =
        game.blind.type == BlindType::Small ? 1 : 2;
    CHECK(game.blind.board.size() ==
          (intro ? introSockets
                 : static_cast<size_t>(game.run.boardConfig.positions())));
    CHECK(game.blind.songMap.size() == (intro ? introSockets : 4));
    for (const auto& step : game.blind.songMap)
      CHECK(step.rootPc == 0 || step.rootPc == 5 || step.rootPc == 7 ||
            step.rootPc == 9 || step.rootPc == 4);
    // The complete current Song Map chord is dealt into the Hand. This keeps
    // the beginner route available even though the deck includes all sharps.
    std::set<int> needed;
    for (const auto& family : chordFamilies())
      if (family.type == game.blind.songMap[0].type)
        for (int offset : family.offsets)
          needed.insert((game.blind.songMap[0].rootPc + offset) % 12);
    for (int pc : needed) {
      bool held = false;
      for (const auto& card : game.blind.hand)
        if (card.pitchClass == pc) held = true;
      CHECK(held);
    }
    if (game.blind.type == BlindType::Boss) {
      CHECK(game.blind.bossRule != BossRuleType::None);
      if (game.blind.bossRule == BossRuleType::TheMute) {
        CHECK(game.blind.mutedPc >= 0 && game.blind.mutedPc < 12);
        CHECK(game.blind.mutedPc == 1 || game.blind.mutedPc == 3 ||
              game.blind.mutedPc == 6 || game.blind.mutedPc == 8 ||
              game.blind.mutedPc == 10);
      }
    } else {
      CHECK(game.blind.bossRule == BossRuleType::None);
    }
    // Place something and perform: the Board is the scoring object.
    std::vector<Placement> put;
    for (int i = 0; i < std::min(3, static_cast<int>(game.blind.board.size()));
         ++i)
      put.push_back({i, i});
    CHECK(game.commitHand(put));
    auto result = game.performBlind();
    CHECK(game.blind.performed);
    game.blind.score = game.blind.target;  // simulate clearing the blind
    game.grantBlindReward();
    bool hasNext = game.advanceBlind();
    if (blindCount < 8) {
      CHECK(hasNext);
      game.generateAudition();
      game.answerAudition(game.audition.correctIndex);
      game.generateShop();
    } else {
      CHECK(!hasNext);  // Ante 3 Boss Blind cleared: the run is won
    }
  }
  CHECK(game.run.deck.size() == 22 + 8);  // 8 correct Calibrations
  CHECK(game.run.usedBossRules.size() == 3);
  CHECK(game.run.usedBossRules[0] != game.run.usedBossRules[1]);
  CHECK(game.run.usedBossRules[1] != game.run.usedBossRules[2]);
  CHECK(game.run.usedBossRules[0] != game.run.usedBossRules[2]);
}

// --- 17. Hint ---------------------------------------------------------------

void testHint() {
  Game game(5);
  game.run.ante = 2;  // full Rack and four-step Order
  game.startBlind();
  game.blind.hand = {
      NoteCard{1, 0, 4, std::nullopt},  // C4
      NoteCard{2, 4, 4, std::nullopt},  // E4
      NoteCard{3, 7, 4, std::nullopt},  // G4
      NoteCard{4, 2, 2, std::nullopt},  // D2
      NoteCard{5, 5, 2, std::nullopt},  // F2
      NoteCard{6, 1, 2, std::nullopt},  // C#2
      NoteCard{7, 8, 2, std::nullopt},  // G#2
      NoteCard{8, 11, 4, std::nullopt}, // B4
  };
  PatternType type;
  int root;
  auto idx = game.bestChordHint(&type, &root);
  CHECK(type == PatternType::MajorNinth);  // C4 D2 E4 G4 B4 hidden in hand
  CHECK(root == 0);
  CHECK(idx.size() == 5);

  // Teaching hints describe goals without revealing card lists.
  auto hint = game.boardHints({});
  CHECK(hint.handType == PatternType::MajorNinth);
  CHECK(hint.handRoot == 0);
  CHECK(hint.handNotes == 5);
  CHECK(hint.handLowestMidi == 38);  // D2, the one note the deepest tier shows

  // Chord upgrade detection: C-E-G on beat 1 + a B4 in hand -> MAJOR 7TH.
  game.blind.board[0] = {NoteCard{50, 0, 4, std::nullopt},
                         NoteCard{51, 4, 4, std::nullopt},
                         NoteCard{52, 7, 4, std::nullopt}};
  hint = game.boardHints({});
  CHECK(hint.chordUpgrade);
  CHECK(hint.upgradeColumn == 0);
  CHECK(hint.upgradeFrom == PatternType::MajorTriad);
  // The best one-card growth from C-E-G with this hand (D2 available) is a
  // ninth-family chord or better; at minimum it must beat the triad.
  CHECK(patternDefinition(hint.upgradeTo).basePoints >
        patternDefinition(PatternType::MajorTriad).basePoints);

  // Melody extension: C4, D4 on beats 1-2; an E4 in hand completes a run.
  game.blind.board.assign(4, {});
  game.blind.board[0] = {NoteCard{60, 0, 4, std::nullopt}};
  game.blind.board[1] = {NoteCard{61, 2, 4, std::nullopt}};
  hint = game.boardHints({});
  CHECK(hint.melodyExtend);
  CHECK(hint.melodyColumn == 2);

  // Familiar-loop guidance counts through the bar line. After C-G-Am-F in
  // measure one, it lights C-E-G for beat 5 rather than restarting its logic.
  game.run.boardConfig.measures = 2;
  game.blind.board.assign(8, {});
  game.blind.board[0] = {NoteCard{70, 0, 3, std::nullopt},
                         NoteCard{71, 4, 3, std::nullopt},
                         NoteCard{72, 7, 3, std::nullopt}};  // C
  game.blind.board[1] = {NoteCard{73, 7, 3, std::nullopt},
                         NoteCard{74, 11, 3, std::nullopt},
                         NoteCard{75, 2, 4, std::nullopt}};  // G
  game.blind.board[2] = {NoteCard{76, 9, 3, std::nullopt},
                         NoteCard{77, 0, 4, std::nullopt},
                         NoteCard{78, 4, 4, std::nullopt}};  // Am
  game.blind.board[3] = {NoteCard{79, 5, 3, std::nullopt},
                         NoteCard{80, 9, 3, std::nullopt},
                         NoteCard{81, 0, 4, std::nullopt}};  // F
  hint = game.boardHints({});
  CHECK(hint.familiarProgression);
  CHECK(hint.progressionColumn == 4);
  CHECK(hint.progressionRoot == 0);
  CHECK(hint.progressionType == PatternType::MajorTriad);
  CHECK(hint.progressionCards.size() == 3);
}

// --- 18. Turn planner ------------------------------------------------------

void testTurnPlanner() {
  Game game(31415);
  game.run.ante = 2;  // full Rack and four-step Order
  game.startBlind();
  game.blind.board.assign(4, {});
  // A deliberately tiny Hand makes the best immediate Board unambiguous:
  // C, E, G stacked on beat 1 completes the first dealt Song Map chord.
  game.blind.hand = {NoteCard{901, 0, 3, std::nullopt},
                     NoteCard{902, 4, 3, std::nullopt},
                     NoteCard{903, 7, 3, std::nullopt}};
  auto plans = game.bestTurnPlans({}, 3);
  CHECK(!plans.empty());
  CHECK(plans[0].placements.size() == 3);
  CHECK(plans[0].songMapSteps == 1);
  CHECK(plans[0].breakdown.total >= 15);
  for (const auto& p : plans[0].placements) CHECK(p.column == 0);
  std::string error;
  CHECK(game.validatePlacements(plans[0].placements, &error));

  // A four-measure Board is still a legal input to the bounded planner.
  game.run.boardConfig.measures = kMaxMeasures;
  game.startBlind();
  plans = game.bestTurnPlans({}, 3);
  CHECK(!plans.empty());
  CHECK(game.validatePlacements(plans[0].placements, &error));
}

// --- 19. Teaching helpers ---------------------------------------------------

void testTeachingHelpers() {
  // Chord recipes spell pitch classes from any root.
  CHECK(chordRecipe(PatternType::MajorTriad, 0) == "C E G");
  CHECK(chordRecipe(PatternType::MinorTriad, 9) == "A C E");
  CHECK(chordRecipe(PatternType::DominantSeventh, 7) == "G B D F");
  CHECK(chordRecipe(PatternType::DominantNinth, 7) == "G A B D F");
  CHECK(chordRecipe(PatternType::Single, 0).empty());  // not a chord

  // Triad completion: C + E wants a G for C MAJOR.
  int missing, root;
  PatternType type;
  CHECK(triadCompletion(col({C4, E4}), &missing, &type, &root));
  CHECK(missing == 7 && type == PatternType::MajorTriad && root == 0);
  // C + G (a fifth) completes to C MAJOR with an E.
  CHECK(triadCompletion(col({C4, G4}), &missing, &type, &root));
  CHECK(missing == 4 && type == PatternType::MajorTriad && root == 0);
  // A + C completes to F MAJOR (F A C) - major families are tried first.
  CHECK(triadCompletion(col({A3, C4}), &missing, &type, &root));
  CHECK(missing == 5 && type == PatternType::MajorTriad && root == 5);
  // One pitch class or three: no completion tip.
  CHECK(!triadCompletion(col({C4, C5}), &missing, &type, &root));
  CHECK(!triadCompletion(col({C4, E4, G4}), &missing, &type, &root));
}

// --- 20. Dissonance, arrangement, Sustain, tuning ----------------------------

void testResonance() {
  // A non-scoring semitone clash costs Points...
  auto clash = score(board({{C4, Cs4, E4, G4}}));
  CHECK(clash.points == 15 - 5);  // C major minus one C#-vs-C clash
  auto flags = clashFlags(col({C4, Cs4, E4, G4}),
                          analyzeBoard(board({{C4, Cs4, E4, G4}}))
                              .vertical[0]
                              ->scoringIdx);
  CHECK(!flags[0] && flags[1] && !flags[2] && !flags[3]);
  // ...but chords whose OWN tones sit a semitone apart never clash: the B
  // against C inside C major 7th is legitimate harmony.
  CHECK(clashPairCount(col({C4, E4, G4, B4}),
                       analyzeBoard(board({{C4, E4, G4, B4}}))
                           .vertical[0]
                           ->scoringIdx) == 0);
  CHECK(score(board({{C4, E4, G4, B4}})).points == 20);
  // Points never go below zero.
  CHECK(score(board({{C4, Cs4}})).points >= 0);
  CHECK(score(board({{C4, Cs4}})).total >= 0);

  // Arrangement bonus: harmony AND melody together.
  auto arranged = score(board({{C4, E4, G4}, {C4}, {D4}, {E4}}));
  // C major 15 + scale run (C D E) 10 + arrangement 10 = 35, mult 1+1.
  CHECK(arranged.points == 35 && arranged.mult == 2);
  // Chords alone or melody alone earn no arrangement bonus.
  CHECK(score(board({{C4, E4, G4}})).points == 15);
  CHECK(score(board({{C4}, {D4}, {E4}})).points == 10);

  // A whole familiar phrase has a visible, meaningful payoff. This is the
  // route the Song Map teaches: C -> G -> Am -> F.
  auto songLoop = score(board({{C4, E4, G4}, {G3, B3, D4},
                               {A3, C4, E4}, {F3, A3, C4}}));
  CHECK(songLoop.points == 80);
  CHECK(songLoop.mult == 2);
  CHECK(songLoop.total == 160);

  // Sustain: the card also sounds and scores on the following beat.
  Game game(21);
  game.startBlind();
  game.blind.board.assign(4, {});
  game.blind.hand[0] = NoteCard{700, 0, 4, NoteEffectType::Sustain};  // C4
  CHECK(game.commitHand({{0, 0}}));
  auto cols = game.boardColumns();
  CHECK(cols[0].size() == 1);
  CHECK(cols[1].size() == 1);       // the sustained copy
  CHECK(cols[1][0].cardId == 700);
  CHECK(cols[2].empty());           // no chain reaction

  // Note tuning: +5 base Points whenever the card scores.
  Game tuneGame(22);
  tuneGame.run.money = 10;
  tuneGame.generateShop();
  CHECK(tuneGame.shop.offers[4].kind == ShopOffer::Kind::NoteTuning);
  int cardId = tuneGame.run.deck[0].id;
  tuneGame.buyNoteTuning(4, cardId);
  CHECK(tuneGame.run.deck[0].basePoints == kNoteTuningBonus);
  CHECK(tuneGame.run.money == 10 - kNoteTuningCost);
  // A tuned scoring note adds its base Points.
  BoardColumns tuned(1);
  BoardNote n = note(C4);
  n.basePoints = kNoteTuningBonus;
  tuned[0] = {n};
  CHECK(score(tuned).points == 5 + kNoteTuningBonus);
}

// --- 20. One-beat economy, THE CUT, and held notes ---------------------------

void testCutAndHeldNotes() {
  // THE CUT: the final beat is silenced.
  Game game(31);
  game.run.ante = 2;  // full Rack
  game.startBlind();
  game.blind.bossRule = BossRuleType::TheCut;
  game.blind.disabledFrom = static_cast<int>(game.blind.board.size()) - 1;
  std::string err;
  CHECK(!game.validatePlacements(
      {{0, static_cast<int>(game.blind.board.size()) - 1}}, &err));
  CHECK(game.validatePlacements({{0, 0}}, &err));
  // The boss pool now holds four rules; a run still uses three distinct.
  CHECK(kBossRuleCount == 4);

  // Sustain: one tail beat. Whole Note: three. Tails are marked and capped
  // by the board edge.
  Game hold(32);
  hold.startBlind();
  hold.blind.bossRule = BossRuleType::None;
  hold.blind.disabledFrom = -1;
  hold.blind.board.assign(4, {});
  hold.blind.hand[0] = NoteCard{800, 0, 4, NoteEffectType::WholeNote};  // C4
  CHECK(hold.commitHand({{0, 0}}));
  auto cols = hold.boardColumns();
  CHECK(cols[0].size() == 1 && !cols[0][0].sustainTail);
  CHECK(cols[1].size() == 1 && cols[1][0].sustainTail);
  CHECK(cols[2].size() == 1 && cols[2][0].sustainTail);
  CHECK(cols[3].size() == 1 && cols[3][0].sustainTail);

  // Damped scoring: a tuned held card pays its Points once, on its beat.
  BoardColumns held(2);
  BoardNote src = note(C4);
  src.basePoints = 10;
  BoardNote tail = src;
  tail.sustainTail = true;
  held[0] = {src, note(E4), note(G4)};
  held[1] = {tail, note(E4), note(G4)};
  auto bd = score(held);
  // Two C-major beats (15 each) + arrangement none (no melody) and the
  // tuning bonus once: 15 + 10 + 15 = 40.
  CHECK(bd.points == 15 + 10 + 15);

  // Tails hold harmony but do not feed the Organ's 6-card count.
  BoardColumns organCols(1);
  organCols[0] = {note(C4), note(E4), note(G4), note(C5), note(E5)};
  BoardNote t2 = note(G5);
  t2.sustainTail = true;
  organCols[0].push_back(t2);  // six notes, but only five real cards
  CHECK(score(organCols, {InstrumentType::Organ}).mult == 1);
  organCols[0][5].sustainTail = false;  // a real sixth card: Organ fires
  CHECK(score(organCols, {InstrumentType::Organ}).mult == 2);

  // Applying Sustain to a sustaining card grows it into a Whole Note.
  Game up(33);
  up.run.money = 20;
  up.generateShop();
  up.shop.offers[2] =
      ShopOffer{ShopOffer::Kind::NoteEffectService, InstrumentType::Piano,
                PatternType::Single, NoteEffectType::Sustain,
                BoardUpgradeType::ExtraBeat, NoteCard{},
                kNoteEffectServiceCost, false};
  int cardId = up.run.deck[0].id;
  up.buyNoteEffect(2, cardId);
  CHECK(up.run.deck[0].effect == NoteEffectType::Sustain);
  up.shop.offers[2].sold = false;
  up.buyNoteEffect(2, cardId);
  CHECK(up.run.deck[0].effect == NoteEffectType::WholeNote);
}

// --- 22. Theme: the color-wheel disguise ------------------------------------

void testTheme() {
  // The wheel is chromatic ROYGBIV: pitch order IS spectral order, and the
  // naturals spell the rainbow with the sharps tucked in between.
  for (int pc = 0; pc < 12; ++pc) {
    CHECK(wheelPos(pc) == pc);
    CHECK(wheelPc(wheelPos(pc)) == pc);
  }
  for (int a = 0; a < 12; ++a)
    for (int b = a + 1; b < 12; ++b) CHECK(colorName(a) != colorName(b));
  CHECK(colorName(0) == "Red");      // C
  CHECK(colorName(2) == "Orange");   // D
  CHECK(colorName(4) == "Yellow");   // E
  CHECK(colorName(5) == "Green");    // F: no in-between at E-F
  CHECK(colorName(7) == "Blue");     // G
  CHECK(colorName(9) == "Indigo");   // A
  CHECK(colorName(11) == "Violet");  // B: no in-between at B-C
  CHECK(colorName(1) == "Rust");     // C#: between Red and Orange
  CHECK(crystalName(60) == "Mid Red");    // C4
  CHECK(crystalName(36) == "Huge Red");   // C2: big crystals hum deep
  // The major triad is the primary triad.
  CHECK(colorRecipe(PatternType::MajorTriad, 0) == "Red Yellow Blue");
  CHECK(colorRecipe(PatternType::MinorTriad, 0) == "Red Amber Blue");
  CHECK(colorRecipe(PatternType::Single, 0).empty());

  // Mix hue behaves like paint; mix vividness is honest interval
  // consonance (not hue geometry).
  double s = 0.0;
  double h = mixHue({0}, &s);  // Red alone: pure
  CHECK(std::abs(h) < 1e-6 && std::abs(s - 1.0) < 1e-6);
  h = mixHue({0, 7}, &s);  // perfect fifth rings: fully vivid
  CHECK(s > 0.95);
  CHECK(h > 250.0 && h < 340.0);  // red + blue leans violet, like paint
  mixHue({0, 4, 7}, &s);  // Bright Trio: vivid
  CHECK(s > 0.9);
  mixHue({0, 1}, &s);  // touching semitone: full smear
  CHECK(s < 0.05);
  mixHue({0, 6}, &s);  // tritone: strained but not destroyed
  CHECK(s > 0.1 && s < 0.4);
  // Smeared mixes wash toward grey in the terminal palette.
  CHECK(hueToXterm256(0.0, 0.05) == 246);
}

}  // namespace

int main() {
  testFrequency();
  testVerticalChords();
  testTwoNotePatterns();
  testStackReduction();
  testRange();
  testHorizontal();
  testChordSpam();
  testBossRules();
  testNoteEffects();
  testInstruments();
  testPatternLevels();
  testPlacement();
  testBoardConfig();
  testBlindFlow();
  testDeterminism();
  testFullRunWiring();
  testHint();
  testTurnPlanner();
  testTeachingHelpers();
  testResonance();
  testCutAndHeldNotes();
  testTheme();
  std::printf("All %d checks passed.\n", g_checks);
  return 0;
}

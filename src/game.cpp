#include "game.hpp"

#include <algorithm>
#include <cassert>

#include "theme.hpp"

namespace notehand {

namespace {

const std::array<int, 7> kNaturalPcs = {0, 2, 4, 5, 7, 9, 11};  // C D E F G A B

struct SongMapTemplate {
  const char* name;
  std::array<SongMapStep, 4> steps;
};

// These maps live in C major because they are a clear first language, not
// because the Deck is restricted to white keys. Sharps are available from the
// first Hand for color, alternate chords, and melody experiments.
const std::array<SongMapTemplate, 4> kSongMaps = {{
    {"OPEN ROAD", {{{0, PatternType::MajorTriad}, {7, PatternType::MajorTriad},
                     {9, PatternType::MinorTriad}, {5, PatternType::MajorTriad}}}},
    {"HOME AGAIN", {{{9, PatternType::MinorTriad}, {5, PatternType::MajorTriad},
                      {0, PatternType::MajorTriad}, {7, PatternType::MajorTriad}}}},
    {"SLOW RISE", {{{0, PatternType::MajorTriad}, {9, PatternType::MinorTriad},
                     {5, PatternType::MajorTriad}, {7, PatternType::MajorTriad}}}},
    {"WINDOW LIGHT", {{{5, PatternType::MajorTriad}, {0, PatternType::MajorTriad},
                        {7, PatternType::MajorTriad}, {0, PatternType::MajorTriad}}}},
}};

}  // namespace

Game::Game(std::uint64_t seed) {
  run.seed = seed;
  run.rng.seed(seed);
  run.patternLevels.fill(1);
  // The starting distribution follows the color-theory hierarchy, which is
  // secretly the harmonic one, and matches Order demand exactly (worst
  // case across all four maps: Red x3, other naturals x2, sharps x0):
  //   primaries Red/Yellow/Blue (the home trio)  x3  in Huge/Big/Mid
  //   the other naturals                         x2  in Big/Mid
  //   the five in-between shades                 x1  in Mid
  // 22 crystals. The abundant colors are exactly what the scaling
  // endgames feed on: duplicate primaries are span pay, Doubler food, and
  // the first 6-crystal Dynamo stacks. Never shrink this without
  // re-checking Order feasibility color by color.
  for (int pc : {0, 4, 7})
    for (int octave : {2, 3, 4})
      run.deck.push_back({run.nextCardId++, pc, octave, std::nullopt});
  for (int pc : {2, 5, 9, 11})
    for (int octave : {3, 4})
      run.deck.push_back({run.nextCardId++, pc, octave, std::nullopt});
  for (int pc : {1, 3, 6, 8, 10})
    run.deck.push_back({run.nextCardId++, pc, 4, std::nullopt});
}

// ---------------------------------------------------------------------------
// Blind flow
// ---------------------------------------------------------------------------

void Game::startBlind() {
  blind = BlindState{};
  blind.type = run.blindType;
  blind.target = blindTarget(run.ante, blind.type);
  int mapIndex = 0;  // the first Blind is the tutorial-friendly Open Road
  if (run.lastSongMapIndex >= 0) {
    std::uniform_int_distribution<int> pick(0, static_cast<int>(kSongMaps.size()) - 2);
    mapIndex = pick(run.rng);
    if (mapIndex >= run.lastSongMapIndex) ++mapIndex;
  }
  run.lastSongMapIndex = mapIndex;
  blind.songMap.assign(kSongMaps[mapIndex].steps.begin(),
                        kSongMaps[mapIndex].steps.end());
  blind.songMapName = kSongMaps[mapIndex].name;
  blind.board.assign(run.boardConfig.positions(), {});
  // The on-ramp: Ante 1 teaches one socket at a time. The Small Blind is a
  // single socket and a single blend - the whole game in miniature. The Big
  // Blind is a two-step sequence. The Boss opens the full four-step Order,
  // and from Ante 2 on every Blind uses the full Rack.
  if (run.ante == 1 && blind.type != BlindType::Boss) {
    const int introSteps = blind.type == BlindType::Small ? 1 : 2;
    blind.songMap.resize(introSteps);
    const int introPositions =
        introSteps * std::max(1, run.boardConfig.subdivisions);
    if (static_cast<int>(blind.board.size()) > introPositions)
      blind.board.resize(introPositions);
  }
  if (blind.type == BlindType::Boss) {
    // Pick a boss rule not yet used this run; reset the pool if exhausted.
    std::vector<BossRuleType> pool;
    for (int i = 0; i < kBossRuleCount; ++i) {
      BossRuleType r = static_cast<BossRuleType>(i);
      // THE SEAL only appears once the Rack has grown: sealing a socket of
      // the minimum four-socket Rack would make the four-step Order - the
      // promised route - physically impossible.
      if (r == BossRuleType::TheCut && run.boardConfig.positions() <= 4)
        continue;
      if (std::find(run.usedBossRules.begin(), run.usedBossRules.end(), r) ==
          run.usedBossRules.end())
        pool.push_back(r);
    }
    if (pool.empty()) {
      run.usedBossRules.clear();
      for (int i = 0; i < kBossRuleCount; ++i)
        pool.push_back(static_cast<BossRuleType>(i));
    }
    std::uniform_int_distribution<size_t> pick(0, pool.size() - 1);
    blind.bossRule = pool[pick(run.rng)];
    run.usedBossRules.push_back(blind.bossRule);
    if (blind.bossRule == BossRuleType::TheMute) {
      // The beginner Song Map is deliberately C-G-Am-F. A boss may add a
      // wrinkle, but it must not randomly delete the first comprehensible
      // route through the game.
      const std::array<int, 5> colorTones = {1, 3, 6, 8, 10};
      std::uniform_int_distribution<size_t> pc(0, colorTones.size() - 1);
      blind.mutedPc = colorTones[pc(run.rng)];
    }
    if (blind.bossRule == BossRuleType::TheCut)
      blind.disabledFrom =
          run.boardConfig.positions() - run.boardConfig.subdivisions;
  }
  blind.drawPile = run.deck;  // fresh shuffled copy of the current Deck
  std::shuffle(blind.drawPile.begin(), blind.drawPile.end(), run.rng);
  drawToHandSize();
}

bool Game::isFinalBlind() const {
  return run.ante == kAnteCount && blind.type == BlindType::Boss;
}

void Game::drawToHandSize() {
  auto refillDrawPile = [&]() {
    if (!blind.drawPile.empty() || blind.discardPile.empty()) return;
    blind.drawPile.swap(blind.discardPile);
    std::shuffle(blind.drawPile.begin(), blind.drawPile.end(), run.rng);
  };
  auto drawPitchClass = [&](int pitchClass) {
    refillDrawPile();
    auto it = std::find_if(blind.drawPile.rbegin(), blind.drawPile.rend(),
                           [&](const NoteCard& card) {
                             return card.pitchClass == pitchClass;
                           });
    if (it == blind.drawPile.rend()) return false;
    blind.hand.push_back(*it);
    blind.drawPile.erase(std::next(it).base());
    return true;
  };

  // Remove luck from the beginner route. The rest of the Hand remains a
  // genuine musical puzzle, but it always contains the missing tones for the
  // next compatible Song Map chord whenever those cards remain in the Deck.
  // That means black keys can be explored without starving the clear route.
  if (!blind.songMap.empty()) {
    BoardColumns columns = boardColumns();
    BoardAnalysis analysis = analyzeBoard(columns);
    const int subdivisions = std::max(1, run.boardConfig.subdivisions);
    const int mapSize = static_cast<int>(blind.songMap.size());
    for (int column = 0; column < static_cast<int>(columns.size());
         column += subdivisions) {
      const SongMapStep& step =
          blind.songMap[(column / subdivisions) % mapSize];
      if (analysis.vertical[column] && analysis.vertical[column]->type == step.type &&
          analysis.vertical[column]->rootPc == step.rootPc)
        continue;
      std::set<int> required;
      for (const auto& family : chordFamilies())
        if (family.type == step.type)
          for (int offset : family.offsets)
            required.insert((step.rootPc + offset) % 12);
      std::set<int> present;
      for (const auto& note : columns[column]) present.insert(note.pitchClass);
      for (int pc : required) {
        if (present.count(pc) || static_cast<int>(blind.hand.size()) >= kHandSize)
          continue;
        bool inHand = std::any_of(blind.hand.begin(), blind.hand.end(),
                                  [&](const NoteCard& card) {
                                    return card.pitchClass == pc;
                                  });
        if (!inHand) drawPitchClass(pc);
      }
      break;
    }
  }
  while (static_cast<int>(blind.hand.size()) < kHandSize) {
    refillDrawPile();
    if (blind.drawPile.empty()) return;  // no cards remain anywhere
    blind.hand.push_back(blind.drawPile.back());
    blind.drawPile.pop_back();
  }
}

BoardColumns Game::boardColumns(const std::vector<Placement>& staged) const {
  BoardColumns columns(blind.board.size());
  auto decorate = [&](const NoteCard& card) {
    BoardNote n;
    n.cardId = card.id;
    n.pitchClass = card.pitchClass;
    n.midi = card.midi();
    n.effect = card.effect;
    n.basePoints = card.basePoints;
    n.muted = blind.bossRule == BossRuleType::TheMute &&
              card.pitchClass == blind.mutedPc;
    return n;
  };
  auto place = [&](const NoteCard& card, int column) {
    columns[column].push_back(decorate(card));
    // Held notes: Sustain rings one extra beat, a Whole Note three. Tails
    // keep forming harmony but are marked so they pay Points only once.
    int tailBeats = 0;
    if (card.effect && *card.effect == NoteEffectType::Sustain) tailBeats = 1;
    if (card.effect && *card.effect == NoteEffectType::WholeNote)
      tailBeats = 3;
    for (int k = 1; k <= tailBeats; ++k) {
      int col = column + k;
      if (col >= static_cast<int>(columns.size())) break;
      if (blind.disabledFrom >= 0 && col >= blind.disabledFrom) break;
      if (columns[col].size() >= static_cast<size_t>(kMaxStackHeight)) break;
      BoardNote tail = decorate(card);
      tail.sustainTail = true;
      columns[col].push_back(tail);
    }
  };
  for (size_t t = 0; t < blind.board.size(); ++t)
    for (const NoteCard& card : blind.board[t])
      place(card, static_cast<int>(t));
  for (const Placement& p : staged)
    if (p.column >= 0 && p.column < static_cast<int>(columns.size()) &&
        p.handIndex >= 0 && p.handIndex < static_cast<int>(blind.hand.size()))
      place(blind.hand[p.handIndex], p.column);
  return columns;
}

bool Game::validatePlacements(const std::vector<Placement>& staged,
                              std::string* error) const {
  auto fail = [&](const std::string& msg) {
    if (error) *error = msg;
    return false;
  };
  if (staged.empty()) return fail("Select at least one crystal to place.");
  if (static_cast<int>(staged.size()) > blind.maxPlacements())
    return fail("At most " + std::to_string(blind.maxPlacements()) +
                " crystals per Turn.");
  if (blind.turnsLeft <= 0) return fail("No Turns left.");
  std::vector<int> uses(blind.hand.size(), 0);
  std::vector<int> added(blind.board.size(), 0);
  for (const Placement& p : staged) {
    if (p.handIndex < 0 || p.handIndex >= static_cast<int>(blind.hand.size()))
      return fail("Invalid crystal.");
    if (p.column < 0 || p.column >= static_cast<int>(blind.board.size()))
      return fail("Invalid Rack position.");
    if (blind.disabledFrom >= 0 && p.column >= blind.disabledFrom)
      return fail("THE SEAL has closed that socket.");
    const NoteCard& card = blind.hand[p.handIndex];
    int maxUses =
        card.effect && *card.effect == NoteEffectType::Echo ? 2 : 1;
    if (++uses[p.handIndex] > maxUses)
      return fail(crystalName(card.midi()) +
                  (maxUses == 2 ? " can be placed at most twice."
                                : " can only be placed once."));
    if (static_cast<int>(blind.board[p.column].size()) + ++added[p.column] >
        kMaxStackHeight)
      return fail("Socket " + std::to_string(p.column + 1) + " is full (" +
                  std::to_string(kMaxStackHeight) + " crystals max).");
  }
  return true;
}

bool Game::commitHand(const std::vector<Placement>& staged) {
  if (!validatePlacements(staged, nullptr)) return false;
  for (const Placement& p : staged)
    blind.board[p.column].push_back(blind.hand[p.handIndex]);
  // Remove the placed physical cards from the hand (once each, even when an
  // Echo card produced two placements).
  std::vector<int> uniqueIdx;
  for (const Placement& p : staged) uniqueIdx.push_back(p.handIndex);
  std::sort(uniqueIdx.begin(), uniqueIdx.end());
  uniqueIdx.erase(std::unique(uniqueIdx.begin(), uniqueIdx.end()),
                  uniqueIdx.end());
  for (auto it = uniqueIdx.rbegin(); it != uniqueIdx.rend(); ++it)
    blind.hand.erase(blind.hand.begin() + *it);
  blind.turnsLeft -= 1;
  drawToHandSize();
  return true;
}

bool Game::performDiscard(const std::vector<int>& handIndices) {
  if (blind.discardsLeft <= 0 || handIndices.empty() ||
      handIndices.size() > static_cast<size_t>(kMaxPlacementsPerTurn))
    return false;
  std::vector<int> uniqueIdx(handIndices);
  std::sort(uniqueIdx.begin(), uniqueIdx.end());
  uniqueIdx.erase(std::unique(uniqueIdx.begin(), uniqueIdx.end()),
                  uniqueIdx.end());
  if (uniqueIdx.front() < 0 ||
      uniqueIdx.back() >= static_cast<int>(blind.hand.size()))
    return false;
  for (auto it = uniqueIdx.rbegin(); it != uniqueIdx.rend(); ++it) {
    blind.discardPile.push_back(blind.hand[*it]);
    blind.hand.erase(blind.hand.begin() + *it);
  }
  blind.discardsLeft -= 1;
  drawToHandSize();
  return true;
}

// ---------------------------------------------------------------------------
// Turn planner
// ---------------------------------------------------------------------------

std::vector<BoardPlan> Game::bestTurnPlans(
    const std::vector<Placement>& staged, int maxPlans) const {
  if (maxPlans <= 0 || blind.hand.empty() || blind.turnsLeft <= 0) return {};

  // The exact scorer is deliberately shared with Perform. Advice must never
  // say a branch is good and then produce a different result when played.
  auto evaluate = [&](const std::vector<Placement>& plan) {
    BoardScoreContext ctx;
    ctx.columns = boardColumns(plan);
    ctx.analysis = analyzeBoard(ctx.columns);
    ctx.config = run.boardConfig;
    ctx.patternLevels.assign(run.patternLevels.begin(), run.patternLevels.end());
    ctx.instruments = run.instruments;
    ctx.bossRule = blind.bossRule;
    ctx.songMap = blind.songMap;
    ScoreBreakdown breakdown = scoreBoard(ctx);
    return std::make_pair(std::move(breakdown), std::move(ctx.analysis));
  };

  auto mapProgress = [&](const BoardAnalysis& analysis) {
    if (blind.songMap.empty()) return 0;
    int complete = 0;
    const int subdivisions = std::max(1, run.boardConfig.subdivisions);
    const int mapSize = static_cast<int>(blind.songMap.size());
    for (int column = 0; column < static_cast<int>(analysis.vertical.size());
         column += subdivisions) {
      const SongMapStep& step =
          blind.songMap[(column / subdivisions) % mapSize];
      if (analysis.vertical[column] &&
          analysis.vertical[column]->type == step.type &&
          analysis.vertical[column]->rootPc == step.rootPc)
        ++complete;
    }
    return complete;
  };

  auto planKey = [](const std::vector<Placement>& plan) {
    std::vector<Placement> ordered = plan;
    std::sort(ordered.begin(), ordered.end(), [](const Placement& a,
                                                  const Placement& b) {
      return a.handIndex != b.handIndex ? a.handIndex < b.handIndex
                                         : a.column < b.column;
    });
    std::string key;
    for (const auto& p : ordered)
      key += std::to_string(p.handIndex) + ":" + std::to_string(p.column) + ";";
    return key;
  };

  // A candidate is legal using the same physical-card and stack rules as a
  // real Turn. We validate partial plans here because a full validation needs
  // at least one placement and all planned cards at once.
  auto canAdd = [&](const std::vector<Placement>& plan, int handIndex,
                    int column) {
    if (column < 0 || column >= static_cast<int>(blind.board.size())) return false;
    if (static_cast<int>(plan.size()) >= blind.maxPlacements()) return false;
    std::vector<int> uses(blind.hand.size(), 0);
    std::vector<int> stacks(blind.board.size(), 0);
    for (size_t t = 0; t < blind.board.size(); ++t)
      stacks[t] = static_cast<int>(blind.board[t].size());
    for (const auto& p : plan) {
      if (p.handIndex < 0 || p.handIndex >= static_cast<int>(blind.hand.size()) ||
          p.column < 0 || p.column >= static_cast<int>(stacks.size()))
        return false;
      ++uses[p.handIndex];
      ++stacks[p.column];
    }
    const NoteCard& card = blind.hand[handIndex];
    const int maxUses = card.effect && *card.effect == NoteEffectType::Echo ? 2 : 1;
    return uses[handIndex] < maxUses && stacks[column] < kMaxStackHeight;
  };

  struct Node {
    std::vector<Placement> placements;
    ScoreBreakdown breakdown;
    BoardAnalysis analysis;
    int mapSteps = 0;
  };
  auto [baseScore, baseAnalysis] = evaluate(staged);
  const int baseMapSteps = mapProgress(baseAnalysis);
  Node root{staged, std::move(baseScore), std::move(baseAnalysis), baseMapSteps};

  auto stronger = [&](const Node& a, const Node& b) {
    if (a.breakdown.total != b.breakdown.total)
      return a.breakdown.total > b.breakdown.total;
    if (a.mapSteps != b.mapSteps) return a.mapSteps > b.mapSteps;
    if (a.breakdown.points != b.breakdown.points)
      return a.breakdown.points > b.breakdown.points;
    if (a.placements.size() != b.placements.size())
      return a.placements.size() < b.placements.size();
    return planKey(a.placements) < planKey(b.placements);
  };

  // Eight cards across up to sixteen beats has millions of literal move
  // orders. A compact beam retains the best 8 partial boards after every
  // depth while considering every one-note continuation in the relevant beat
  // window. The TUI caches the result until the Hand or Board changes, so
  // advice remains immediate.
  constexpr size_t kBeamWidth = 8;
  std::vector<Node> frontier = {root};
  std::vector<Node> candidates;

  // A long Board does not mean every empty beat is equally meaningful this
  // Turn. Search the next phrase window first, then existing harmony and its
  // immediate melodic neighbors. This keeps a 16-beat Board responsive while
  // still exposing every sensible direction from the Hand in front of us.
  std::vector<int> candidateColumns;
  auto addCandidateColumn = [&](int column) {
    if (column < 0 || column >= static_cast<int>(blind.board.size())) return;
    if (std::find(candidateColumns.begin(), candidateColumns.end(), column) ==
        candidateColumns.end())
      candidateColumns.push_back(column);
  };
  const int subdivisions = std::max(1, run.boardConfig.subdivisions);
  int nextMapColumn = -1;
  if (!blind.songMap.empty()) {
    const int mapSize = static_cast<int>(blind.songMap.size());
    for (int column = 0;
         column < static_cast<int>(root.analysis.vertical.size());
         column += subdivisions) {
      const SongMapStep& step =
          blind.songMap[(column / subdivisions) % mapSize];
      if (!root.analysis.vertical[column] ||
          root.analysis.vertical[column]->type != step.type ||
          root.analysis.vertical[column]->rootPc != step.rootPc) {
        nextMapColumn = column;
        break;
      }
    }
  }
  if (nextMapColumn >= 0)
    for (int i = 0; i < 4; ++i)
      addCandidateColumn(nextMapColumn + i * subdivisions);
  for (int column = 0; column < static_cast<int>(blind.board.size()); ++column) {
    if (blind.board[column].empty()) continue;
    addCandidateColumn(column);
    addCandidateColumn(column - 1);
    addCandidateColumn(column + 1);
  }
  for (const auto& placement : staged) {
    addCandidateColumn(placement.column);
    addCandidateColumn(placement.column - 1);
    addCandidateColumn(placement.column + 1);
  }
  if (candidateColumns.empty()) addCandidateColumn(0);
  if (candidateColumns.size() > 8) candidateColumns.resize(8);

  for (int depth = static_cast<int>(staged.size());
       depth < blind.maxPlacements() && !frontier.empty(); ++depth) {
    std::vector<Node> next;
    std::set<std::string> seen;
    for (const Node& node : frontier) {
      for (int handIndex = 0; handIndex < static_cast<int>(blind.hand.size());
           ++handIndex) {
        for (int column : candidateColumns) {
          if (!canAdd(node.placements, handIndex, column)) continue;
          std::vector<Placement> trial = node.placements;
          trial.push_back({handIndex, column});
          const std::string key = planKey(trial);
          if (!seen.insert(key).second) continue;
          auto [score, analysis] = evaluate(trial);
          Node child{std::move(trial), std::move(score), std::move(analysis), 0};
          child.mapSteps = mapProgress(child.analysis);
          candidates.push_back(child);
          next.push_back(std::move(child));
        }
      }
    }
    std::sort(next.begin(), next.end(), stronger);
    if (next.size() > kBeamWidth) next.resize(kBeamWidth);
    frontier = std::move(next);
  }

  std::sort(candidates.begin(), candidates.end(), stronger);
  std::vector<BoardPlan> plans;
  std::set<std::string> returned;
  for (const Node& node : candidates) {
    const std::string key = planKey(node.placements);
    if (!returned.insert(key).second) continue;
    BoardPlan plan;
    plan.placements = node.placements;
    plan.breakdown = node.breakdown;
    plan.scoreGain = node.breakdown.total - root.breakdown.total;
    plan.songMapSteps = node.mapSteps;

    int bestColumn = -1;
    PatternType bestType = PatternType::Single;
    int bestRoot = -1;
    for (const auto& p : node.placements) {
      if (p.column < 0 || p.column >= static_cast<int>(node.analysis.vertical.size()) ||
          !node.analysis.vertical[p.column])
        continue;
      const auto& match = *node.analysis.vertical[p.column];
      if (bestColumn < 0 ||
          patternDefinition(match.type).basePoints >
              patternDefinition(bestType).basePoints) {
        bestColumn = p.column;
        bestType = match.type;
        bestRoot = match.rootPc;
      }
    }
    if (node.mapSteps > baseMapSteps)
      plan.summary = "Order " + std::to_string(node.mapSteps) + "/" +
                     std::to_string(run.boardConfig.measures * 4);
    else if (bestColumn >= 0)
      plan.summary = patternDisplayName(bestType, bestRoot) + " in socket " +
                     std::to_string(bestColumn + 1);
    else
      plan.summary = "Explore this placement";
    plans.push_back(std::move(plan));
    if (static_cast<int>(plans.size()) >= maxPlans) break;
  }
  return plans;
}

PerformResult Game::performBlind() {
  PerformResult result;
  BoardScoreContext ctx;
  ctx.columns = boardColumns();
  ctx.analysis = analyzeBoard(ctx.columns);
  ctx.config = run.boardConfig;
  ctx.patternLevels.assign(run.patternLevels.begin(), run.patternLevels.end());
  ctx.instruments = run.instruments;
  ctx.bossRule = blind.bossRule;
  ctx.songMap = blind.songMap;

  result.analysis = ctx.analysis;
  result.breakdown = scoreBoard(ctx);
  blind.result = result.breakdown;
  blind.score = result.breakdown.total;
  blind.performed = true;
  result.cleared = blind.score >= blind.target;

  // First-time teaching: collect newly scored pattern types.
  auto note = [&](PatternType t) {
    if (!run.seenPatterns.count(t)) {
      run.seenPatterns.insert(t);
      result.firstTimeExplanations.push_back(patternExplanation(t));
    }
  };
  for (const auto& v : ctx.analysis.vertical)
    if (v) note(v->type);
  for (const auto& h : ctx.analysis.horizontal) note(h.type);
  return result;
}

void Game::grantBlindReward() {
  run.money += blindReward(blind.type);
  run.money += blind.turnsLeft;  // one dollar per unused Turn
}

bool Game::advanceBlind() {
  switch (run.blindType) {
    case BlindType::Small: run.blindType = BlindType::Big; return true;
    case BlindType::Big: run.blindType = BlindType::Boss; return true;
    case BlindType::Boss:
      if (run.ante >= kAnteCount) return false;  // run won
      run.ante += 1;
      run.blindType = BlindType::Small;
      return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Audition
// ---------------------------------------------------------------------------

void Game::generateAudition() {
  audition = AuditionState{};
  // The deck starts chromatic, but the first ear drill stays on natural notes
  // so it teaches the keyboard one landmark at a time.
  std::vector<int> pool;
  if (run.ante == 1)
    pool.assign(kNaturalPcs.begin(), kNaturalPcs.end());
  else
    for (int pc = 0; pc < 12; ++pc) pool.push_back(pc);

  std::uniform_int_distribution<size_t> pick(0, pool.size() - 1);
  int targetPc = pool[pick(run.rng)];
  audition.targetMidi = NoteCard{0, targetPc, 4, std::nullopt}.midi();

  // Three distinct wrong choices from the same pool, same octave.
  std::vector<int> wrongs(pool);
  wrongs.erase(std::remove(wrongs.begin(), wrongs.end(), targetPc),
               wrongs.end());
  std::shuffle(wrongs.begin(), wrongs.end(), run.rng);
  std::vector<int> choicePcs = {targetPc, wrongs[0], wrongs[1], wrongs[2]};
  std::shuffle(choicePcs.begin(), choicePcs.end(), run.rng);
  for (int i = 0; i < 4; ++i) {
    audition.choiceMidis[i] = NoteCard{0, choicePcs[i], 4, std::nullopt}.midi();
    if (choicePcs[i] == targetPc) audition.correctIndex = i;
  }
}

void Game::answerAudition(int choiceIndex) {
  audition.answered = true;
  audition.correct = choiceIndex == audition.correctIndex;
  if (audition.correct) {
    int pc = audition.targetMidi % 12;
    int octave = audition.targetMidi / 12 - 1;
    run.deck.push_back({run.nextCardId++, pc, octave, std::nullopt});
  }
}

// ---------------------------------------------------------------------------
// Shop
// ---------------------------------------------------------------------------

std::vector<BoardUpgradeType> Game::unownedBoardUpgrades() const {
  std::vector<BoardUpgradeType> list;
  // Extra Measure is intentionally repeatable. Double Time is the rare,
  // one-time rhythmic expansion.
  for (int i = static_cast<int>(BoardUpgradeType::DoubleTime);
       i < kBoardUpgradeCount; ++i)
    if (!run.boardUpgrades[i]) list.push_back(static_cast<BoardUpgradeType>(i));
  return list;
}

ShopOffer Game::randomOffer(ShopOffer::Kind kind) {
  ShopOffer offer;
  offer.kind = kind;
  switch (kind) {
    case ShopOffer::Kind::Instrument: {
      std::uniform_int_distribution<int> pick(0, kInstrumentCount - 1);
      offer.instrument = static_cast<InstrumentType>(pick(run.rng));
      offer.cost = instrumentDefinition(offer.instrument).cost;
      break;
    }
    case ShopOffer::Kind::PatternUpgrade: {
      std::uniform_int_distribution<int> pick(0, kPatternTypeCount - 1);
      offer.pattern = static_cast<PatternType>(pick(run.rng));
      offer.cost = kPatternUpgradeCost;
      break;
    }
    case ShopOffer::Kind::NoteEffectService: {
      std::uniform_int_distribution<int> pick(0, kNoteEffectCount - 1);
      offer.effect = static_cast<NoteEffectType>(pick(run.rng));
      offer.cost = kNoteEffectServiceCost;
      break;
    }
    case ShopOffer::Kind::NoteTuning: {
      offer.cost = kNoteTuningCost;
      break;
    }
    case ShopOffer::Kind::NoteCard: {
      // Any chromatic pitch: a precise way to deepen a color already present
      // in the full starter keyboard.
      std::uniform_int_distribution<int> pc(0, 11);
      std::uniform_int_distribution<int> octave(2, 4);
      offer.noteCard = NoteCard{0, pc(run.rng), octave(run.rng), std::nullopt};
      offer.cost = kNoteCardCost;
      break;
    }
    case ShopOffer::Kind::BoardUpgrade: {
      auto pool = unownedBoardUpgrades();
      assert(!pool.empty());
      std::uniform_int_distribution<size_t> pick(0, pool.size() - 1);
      offer.boardUpgrade = pool[pick(run.rng)];
      offer.cost = boardUpgradeDefinition(offer.boardUpgrade).cost;
      break;
    }
  }
  return offer;
}

void Game::generateShop() {
  shop = ShopState{};
  shop.offers.push_back(randomOffer(ShopOffer::Kind::Instrument));
  shop.offers.push_back(randomOffer(ShopOffer::Kind::PatternUpgrade));
  shop.offers.push_back(randomOffer(ShopOffer::Kind::NoteEffectService));
  shop.offers.push_back(randomOffer(ShopOffer::Kind::NoteCard));
  shop.offers.push_back(randomOffer(ShopOffer::Kind::NoteTuning));
  // The Extra Beat shelf: always stocked while the Board can still grow,
  // priced one beat at a time - escalating with beats owned, drifting with
  // the market so some shops are a deal and some are steep.
  if (run.boardConfig.totalBeats() < kMaxTotalBeats) {
    ShopOffer extra;
    extra.kind = ShopOffer::Kind::BoardUpgrade;
    extra.boardUpgrade = BoardUpgradeType::ExtraBeat;
    std::uniform_int_distribution<int> drift(-1, 2);
    extra.cost = std::max(
        2, kExtraBeatBaseCost + run.boardConfig.extraBeats + drift(run.rng));
    shop.offers.push_back(extra);
  }
  if (!unownedBoardUpgrades().empty())
    shop.offers.push_back(randomOffer(ShopOffer::Kind::BoardUpgrade));
}

void Game::rerollShop() {
  if (!canAfford(shop.rerollCost)) return;
  run.money -= shop.rerollCost;
  shop.rerollCost += 1;
  for (auto& offer : shop.offers) {
    if (offer.sold) continue;
    const BoardUpgradeType fixedUpgrade = offer.boardUpgrade;
    offer = randomOffer(offer.kind);
    // The Extra Beat shelf stays a beat after a reroll - at a fresh price.
    if (offer.kind == ShopOffer::Kind::BoardUpgrade &&
        fixedUpgrade == BoardUpgradeType::ExtraBeat) {
      offer.boardUpgrade = BoardUpgradeType::ExtraBeat;
      std::uniform_int_distribution<int> drift(-1, 2);
      offer.cost = std::max(
          2, kExtraBeatBaseCost + run.boardConfig.extraBeats + drift(run.rng));
    }
  }
}

void Game::buyInstrument(int offerIndex, int replaceSlot) {
  ShopOffer& offer = shop.offers[offerIndex];
  if (offer.sold || !canAfford(offer.cost)) return;
  if (replaceSlot < 0) {
    if (static_cast<int>(run.instruments.size()) >= kInstrumentSlots) return;
    run.instruments.push_back(offer.instrument);
  } else {
    run.instruments[replaceSlot] = offer.instrument;
  }
  run.money -= offer.cost;
  offer.sold = true;
}

void Game::buyPatternUpgrade(int offerIndex) {
  ShopOffer& offer = shop.offers[offerIndex];
  if (offer.sold || !canAfford(offer.cost)) return;
  run.patternLevels[static_cast<int>(offer.pattern)] += 1;
  run.money -= offer.cost;
  offer.sold = true;
}

void Game::buyNoteEffect(int offerIndex, int cardId) {
  ShopOffer& offer = shop.offers[offerIndex];
  if (offer.sold || !canAfford(offer.cost)) return;
  for (auto& card : run.deck) {
    if (card.id != cardId) continue;
    // A second Sustain applied to a sustaining card grows it into a
    // Whole Note; otherwise effects only land on effect-free cards.
    if (offer.effect == NoteEffectType::Sustain && card.effect &&
        *card.effect == NoteEffectType::Sustain) {
      card.effect = NoteEffectType::WholeNote;
    } else if (!card.effect) {
      card.effect = offer.effect;
    } else {
      continue;
    }
    run.money -= offer.cost;
    offer.sold = true;
    return;
  }
}

void Game::buyNoteCard(int offerIndex) {
  ShopOffer& offer = shop.offers[offerIndex];
  if (offer.sold || !canAfford(offer.cost)) return;
  NoteCard card = offer.noteCard;
  card.id = run.nextCardId++;
  run.deck.push_back(card);
  run.money -= offer.cost;
  offer.sold = true;
}

void Game::buyNoteTuning(int offerIndex, int cardId) {
  ShopOffer& offer = shop.offers[offerIndex];
  if (offer.sold || !canAfford(offer.cost)) return;
  for (auto& card : run.deck) {
    if (card.id != cardId) continue;
    card.basePoints += kNoteTuningBonus;
    run.money -= offer.cost;
    offer.sold = true;
    return;
  }
}

void Game::buyBoardUpgrade(int offerIndex) {
  ShopOffer& offer = shop.offers[offerIndex];
  if (offer.sold || !canAfford(offer.cost)) return;
  switch (offer.boardUpgrade) {
    case BoardUpgradeType::ExtraBeat:
      if (run.boardConfig.totalBeats() >= kMaxTotalBeats) return;
      run.boardConfig.extraBeats += 1;
      break;
    case BoardUpgradeType::DoubleTime: {
      int idx = static_cast<int>(offer.boardUpgrade);
      if (run.boardUpgrades[idx]) return;
      run.boardUpgrades[idx] = true;
      run.boardConfig.subdivisions = 2;
      break;
    }
    default: break;
  }
  run.money -= offer.cost;
  offer.sold = true;
}

std::vector<const NoteCard*> Game::effectFreeCards() const {
  std::vector<const NoteCard*> cards;
  for (const auto& card : run.deck)
    if (!card.effect) cards.push_back(&card);
  return cards;
}

// ---------------------------------------------------------------------------
// Hint
// ---------------------------------------------------------------------------

Game::BoardHint Game::boardHints(const std::vector<Placement>& staged) const {
  BoardHint hint;

  // 1. Strongest chord hiding in the hand.
  PatternType type;
  int root;
  std::vector<int> idx = bestChordHint(&type, &root);
  hint.handType = type;
  hint.handRoot = root;
  hint.handNotes = static_cast<int>(idx.size());
  int lowest = 1 << 20;
  for (int i : idx)
    if (blind.hand[i].midi() < lowest) lowest = blind.hand[i].midi();
  hint.handLowestMidi = idx.empty() ? -1 : lowest;

  // Cards already staged this Turn are not available for suggestions.
  std::vector<int> stagedUses(blind.hand.size(), 0);
  for (const auto& p : staged)
    if (p.handIndex >= 0 && p.handIndex < static_cast<int>(blind.hand.size()))
      ++stagedUses[p.handIndex];

  BoardColumns merged = boardColumns(staged);
  BoardAnalysis analysis = analyzeBoard(merged);

  auto decorate = [&](const NoteCard& card) {
    BoardNote n;
    n.cardId = card.id;
    n.pitchClass = card.pitchClass;
    n.midi = card.midi();
    n.effect = card.effect;
    n.basePoints = card.basePoints;
    n.muted = blind.bossRule == BossRuleType::TheMute &&
              card.pitchClass == blind.mutedPc;
    return n;
  };

  // 2. One-card chord upgrade on an occupied beat.
  long long bestDelta = 0;
  for (size_t t = 0; t < merged.size(); ++t) {
    if (merged[t].empty() ||
        merged[t].size() >= static_cast<size_t>(kMaxStackHeight))
      continue;
    long long curPoints = 0;
    PatternType curType = PatternType::Single;
    if (analysis.vertical[t]) {
      curType = analysis.vertical[t]->type;
      curPoints = patternDefinition(curType).basePoints;
    }
    for (size_t i = 0; i < blind.hand.size(); ++i) {
      const NoteCard& card = blind.hand[i];
      int maxUses = card.effect && *card.effect == NoteEffectType::Echo ? 2 : 1;
      if (stagedUses[i] >= maxUses) continue;
      BoardColumns trial(1, merged[t]);
      trial[0].push_back(decorate(card));
      BoardAnalysis one = analyzeBoard(trial);
      if (!one.vertical[0]) continue;
      long long newPoints =
          patternDefinition(one.vertical[0]->type).basePoints;
      if (newPoints - curPoints > bestDelta) {
        bestDelta = newPoints - curPoints;
        hint.chordUpgrade = true;
        hint.upgradeColumn = static_cast<int>(t);
        hint.upgradeFrom = curType;
        hint.upgradeTo = one.vertical[0]->type;
      }
    }
  }

  // 3. One single note that strengthens the melody line.
  long long baseMelody = 0;
  for (const auto& h : analysis.horizontal)
    baseMelody += patternDefinition(h.type).basePoints +
                  horizontalLengthBonus(static_cast<int>(h.melody.size()));
  long long bestMelodyDelta = 0;
  for (size_t t = 0; t < merged.size(); ++t) {
    if (merged[t].size() >= static_cast<size_t>(kMaxStackHeight)) continue;
    for (size_t i = 0; i < blind.hand.size(); ++i) {
      const NoteCard& card = blind.hand[i];
      int maxUses = card.effect && *card.effect == NoteEffectType::Echo ? 2 : 1;
      if (stagedUses[i] >= maxUses) continue;
      BoardColumns trial = merged;
      trial[t].push_back(decorate(card));
      BoardAnalysis after = analyzeBoard(trial);
      long long melody = 0;
      for (const auto& h : after.horizontal)
        melody += patternDefinition(h.type).basePoints +
                  horizontalLengthBonus(static_cast<int>(h.melody.size()));
      if (melody - baseMelody > bestMelodyDelta) {
        bestMelodyDelta = melody - baseMelody;
        hint.melodyExtend = true;
        hint.melodyColumn = static_cast<int>(t);
      }
    }
  }

  // 4. Song Map. Each Blind deals a different, starter-deck-safe phrase.
  // The map turns a random-looking hand into a concrete phrase that repeats
  // across bar lines.
  if (blind.songMap.empty()) return hint;
  const int subdivisions = std::max(1, run.boardConfig.subdivisions);
  const int mapSize = static_cast<int>(blind.songMap.size());
  for (int t = 0; t < static_cast<int>(merged.size()); t += subdivisions) {
    const int slot = (t / subdivisions) % mapSize;
    const int wantedRoot = blind.songMap[slot].rootPc;
    const PatternType wantedType = blind.songMap[slot].type;
    const auto& stack = merged[t];
    if (t < static_cast<int>(analysis.vertical.size()) && analysis.vertical[t] &&
        analysis.vertical[t]->type == wantedType &&
        analysis.vertical[t]->rootPc == wantedRoot)
      continue;  // this Song Map beat is complete; advance to the next one

    std::set<int> required;
    for (const auto& family : chordFamilies())
      if (family.type == wantedType)
        for (int offset : family.offsets)
          required.insert((wantedRoot + offset) % 12);
    std::set<int> present;
    bool compatible = true;
    for (const auto& n : stack) {
      present.insert(n.pitchClass);
      if (!required.count(n.pitchClass)) compatible = false;
    }
    if (!compatible) continue;  // preserve a committed off-map experiment

    hint.familiarProgression = true;
    hint.progressionColumn = t;
    hint.progressionRoot = wantedRoot;
    hint.progressionType = wantedType;
    for (int pc : required) {
      if (present.count(pc)) continue;
      int found = -1;
      for (int i = 0; i < static_cast<int>(blind.hand.size()); ++i) {
        const NoteCard& card = blind.hand[i];
        int maxUses = card.effect && *card.effect == NoteEffectType::Echo ? 2 : 1;
        if (card.pitchClass == pc && stagedUses[i] < maxUses) {
          found = i;
          break;
        }
      }
      if (found >= 0)
        hint.progressionCards.push_back(found);
      else
        hint.progressionMissingPcs.push_back(pc);
    }
    break;
  }
  return hint;
}

std::vector<int> Game::bestChordHint(PatternType* outType,
                                     int* outRootPc) const {
  const int n = static_cast<int>(blind.hand.size());
  if (n == 0) return {};
  const int maxSel = std::min(blind.maxPlacements(), n);
  std::vector<int> bestIdx;
  PatternType bestType = PatternType::Single;
  int bestRoot = -1;
  long long bestPoints = -1;
  size_t bestCount = 0;
  // Evaluate every subset of the hand as a single stacked beat.
  for (int mask = 1; mask < (1 << n); ++mask) {
    if (__builtin_popcount(static_cast<unsigned>(mask)) > maxSel) continue;
    std::vector<int> idx;
    BoardColumns column(1);
    for (int i = 0; i < n; ++i) {
      if (!(mask & (1 << i))) continue;
      idx.push_back(i);
      const NoteCard& card = blind.hand[i];
      BoardNote bn;
      bn.cardId = card.id;
      bn.pitchClass = card.pitchClass;
      bn.midi = card.midi();
      bn.effect = card.effect;
      bn.basePoints = card.basePoints;
      column[0].push_back(bn);
    }
    BoardAnalysis analysis = analyzeBoard(column);
    if (!analysis.vertical[0]) continue;
    const VerticalMatch& m = *analysis.vertical[0];
    // Only suggest subsets where everything selected scores.
    if (m.scoringIdx.size() != idx.size()) continue;
    long long points = patternDefinition(m.type).basePoints;
    if (points > bestPoints ||
        (points == bestPoints && idx.size() > bestCount)) {
      bestPoints = points;
      bestCount = idx.size();
      bestIdx = idx;
      bestType = m.type;
      bestRoot = m.rootPc;
    }
  }
  if (outType) *outType = bestType;
  if (outRootPc) *outRootPc = bestRoot;
  return bestIdx;
}

}  // namespace notehand

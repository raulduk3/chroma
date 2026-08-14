#include "music.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "content.hpp"
#include "theme.hpp"

namespace notehand {

double midiToFrequency(int midi) {
  return 440.0 * std::pow(2.0, (midi - 69) / 12.0);
}

std::string pitchClassName(int pc) {
  static const char* names[12] = {"C",  "C#", "D",  "D#", "E",  "F",
                                  "F#", "G",  "G#", "A",  "A#", "B"};
  return names[((pc % 12) + 12) % 12];
}

std::string noteName(int midi) {
  int pc = midi % 12;
  int octave = midi / 12 - 1;
  return pitchClassName(pc) + std::to_string(octave);
}

bool isChordPattern(PatternType t) {
  return t >= PatternType::MajorTriad && t <= PatternType::MinorThirteenth;
}

bool isHorizontalPattern(PatternType t) {
  return t == PatternType::MajorArpeggio || t == PatternType::MinorArpeggio ||
         t == PatternType::ScaleRun;
}

ChordQuality chordQuality(PatternType t) {
  for (const auto& f : chordFamilies())
    if (f.type == t) return f.quality;
  return ChordQuality::Other;
}

std::string patternName(PatternType t) { return patternDefinition(t).name; }

std::string patternDisplayName(PatternType t, int rootPc) {
  if ((isChordPattern(t) || t == PatternType::MajorArpeggio ||
       t == PatternType::MinorArpeggio) &&
      rootPc >= 0)
    return colorName(rootPc) + std::string(" ") + patternName(t);
  return patternName(t);
}

int topNoteIndex(const std::vector<BoardNote>& stack) {
  int best = 0;
  for (size_t i = 1; i < stack.size(); ++i)
    if (stack[i].midi > stack[best].midi) best = static_cast<int>(i);
  return best;
}

long long rangeBonusPoints(int semitoneSpan) {
  if (semitoneSpan >= 48) return 8;
  if (semitoneSpan >= 36) return 6;
  if (semitoneSpan >= 24) return 4;
  if (semitoneSpan >= 12) return 2;
  return 0;
}

// ---------------------------------------------------------------------------
// Vertical recognition
// ---------------------------------------------------------------------------

namespace {

// The one strongest vertical Pattern for a stack. Stacks reduce to unique
// pitch classes for chord identity; a stack never scores its subsets.
// Strength is base Points (i.e. unique harmonic roles), then most scoring
// note cards, then family table order, then lowest root.
VerticalMatch matchColumn(const std::vector<BoardNote>& stack, int column) {
  VerticalMatch best;
  best.column = column;

  std::set<int> pcs;
  for (const auto& n : stack) pcs.insert(n.pitchClass);

  struct Candidate {
    PatternType type;
    int rootPc;
    int order;  // tie-break: smaller wins
    std::vector<int> scoringIdx;
  };
  std::vector<Candidate> candidates;

  // Chord families (data-driven): every formula pitch class must be present.
  // Doubled chord tones score; pitch classes outside the chord do not.
  {
    int order = 0;
    for (const auto& f : chordFamilies()) {
      for (int root = 0; root < 12; ++root) {
        std::set<int> required;
        for (int off : f.offsets) required.insert((root + off) % 12);
        bool all = true;
        for (int pc : required)
          if (!pcs.count(pc)) { all = false; break; }
        if (!all) continue;
        Candidate c{f.type, root, order, {}};
        for (size_t i = 0; i < stack.size(); ++i)
          if (required.count(stack[i].pitchClass))
            c.scoringIdx.push_back(static_cast<int>(i));
        candidates.push_back(std::move(c));
      }
      ++order;
    }
  }

  // Unison: the exact same pitch at least twice.
  {
    std::set<int> seen;
    for (const auto& n : stack) {
      if (!seen.insert(n.midi).second) continue;
      int count = 0;
      for (const auto& m : stack) count += (m.midi == n.midi);
      if (count < 2) continue;
      Candidate c{PatternType::Unison, -1, 1000, {}};
      for (size_t i = 0; i < stack.size(); ++i)
        if (stack[i].midi == n.midi)
          c.scoringIdx.push_back(static_cast<int>(i));
      candidates.push_back(std::move(c));
    }
  }

  // Perfect Fifth: two pitch classes 7 semitones apart.
  for (int pc : pcs) {
    int upper = (pc + 7) % 12;
    if (!pcs.count(upper)) continue;
    Candidate c{PatternType::PerfectFifth, -1, 1001, {}};
    for (size_t i = 0; i < stack.size(); ++i)
      if (stack[i].pitchClass == pc || stack[i].pitchClass == upper)
        c.scoringIdx.push_back(static_cast<int>(i));
    candidates.push_back(std::move(c));
  }

  // Octave: one pitch class in at least two different octaves.
  for (int pc : pcs) {
    std::set<int> octaves;
    for (const auto& n : stack)
      if (n.pitchClass == pc) octaves.insert(n.midi / 12);
    if (octaves.size() < 2) continue;
    Candidate c{PatternType::Octave, -1, 1002, {}};
    for (size_t i = 0; i < stack.size(); ++i)
      if (stack[i].pitchClass == pc)
        c.scoringIdx.push_back(static_cast<int>(i));
    candidates.push_back(std::move(c));
  }

  // Generic Interval: the two pitch classes covering the most note cards.
  if (pcs.size() >= 2) {
    std::vector<int> pcList(pcs.begin(), pcs.end());
    Candidate bestPair{PatternType::Interval, -1, 1003, {}};
    for (size_t a = 0; a < pcList.size(); ++a) {
      for (size_t b = a + 1; b < pcList.size(); ++b) {
        Candidate c{PatternType::Interval, -1, 1003, {}};
        for (size_t i = 0; i < stack.size(); ++i)
          if (stack[i].pitchClass == pcList[a] ||
              stack[i].pitchClass == pcList[b])
            c.scoringIdx.push_back(static_cast<int>(i));
        if (c.scoringIdx.size() > bestPair.scoringIdx.size()) bestPair = c;
      }
    }
    candidates.push_back(std::move(bestPair));
  }

  // Single: one pitch class; every copy participates.
  if (pcs.size() == 1) {
    Candidate c{PatternType::Single, -1, 1004, {}};
    for (size_t i = 0; i < stack.size(); ++i)
      c.scoringIdx.push_back(static_cast<int>(i));
    candidates.push_back(std::move(c));
  }

  // Equivalent pitch class sets (C6 vs Am7, Csus4 vs Fsus2, symmetric dim7)
  // resolve toward the chord whose root is the bass note.
  int bassPc = 0, bassMidi = 1 << 20;
  for (const auto& n : stack)
    if (n.midi < bassMidi) { bassMidi = n.midi; bassPc = n.pitchClass; }

  const Candidate* chosen = nullptr;
  for (const auto& c : candidates) {
    if (!chosen) { chosen = &c; continue; }
    long long pa = patternDefinition(c.type).basePoints;
    long long pb = patternDefinition(chosen->type).basePoints;
    if (pa != pb) { if (pa > pb) chosen = &c; continue; }
    if (c.scoringIdx.size() != chosen->scoringIdx.size()) {
      if (c.scoringIdx.size() > chosen->scoringIdx.size()) chosen = &c;
      continue;
    }
    bool ca = c.rootPc == bassPc, cb = chosen->rootPc == bassPc;
    if (ca != cb) { if (ca) chosen = &c; continue; }
    if (c.order != chosen->order) {
      if (c.order < chosen->order) chosen = &c;
      continue;
    }
    if (c.rootPc >= 0 && chosen->rootPc >= 0 && c.rootPc < chosen->rootPc)
      chosen = &c;
  }

  if (chosen) {
    best.type = chosen->type;
    best.rootPc = chosen->rootPc;
    best.scoringIdx = chosen->scoringIdx;
  }
  return best;
}

// ---------------------------------------------------------------------------
// Horizontal recognition
// ---------------------------------------------------------------------------

struct MelodyNote {
  int column;
  int noteIdx;
  int midi;
  int pc;
};

// Longest arpeggio window starting at index i of the melody segment: all
// pitch classes stay inside one major or minor triad and all three chord
// tones appear.
int longestArpeggioAt(const std::vector<MelodyNote>& m, size_t i,
                      PatternType* outType, int* outRoot) {
  int bestLen = 0;
  for (int root = 0; root < 12; ++root) {
    for (int quality = 0; quality < 2; ++quality) {
      const int third = quality == 0 ? 4 : 3;
      std::set<int> triad = {root, (root + third) % 12, (root + 7) % 12};
      size_t j = i;
      std::set<int> covered;
      while (j < m.size() && triad.count(m[j].pc)) {
        covered.insert(m[j].pc);
        ++j;
      }
      int len = static_cast<int>(j - i);
      if (len >= 3 && covered.size() == 3 && len > bestLen) {
        bestLen = len;
        *outType = quality == 0 ? PatternType::MajorArpeggio
                                : PatternType::MinorArpeggio;
        *outRoot = root;
      }
    }
  }
  return bestLen;
}

// Longest scale run starting at index i: strictly one direction, every step
// 1 or 2 semitones.
int longestScaleRunAt(const std::vector<MelodyNote>& m, size_t i) {
  if (i + 1 >= m.size()) return 0;
  size_t j = i + 1;
  int dir = 0;
  while (j < m.size()) {
    int d = m[j].midi - m[j - 1].midi;
    if (d == 0 || std::abs(d) > 2) break;
    int sign = d > 0 ? 1 : -1;
    if (dir == 0) dir = sign;
    else if (sign != dir) break;
    ++j;
  }
  int len = static_cast<int>(j - i);
  return len >= 3 ? len : 0;
}

}  // namespace

BoardAnalysis analyzeBoard(const BoardColumns& columns) {
  BoardAnalysis analysis;
  analysis.vertical.resize(columns.size());

  for (size_t t = 0; t < columns.size(); ++t)
    if (!columns[t].empty())
      analysis.vertical[t] = matchColumn(columns[t], static_cast<int>(t));

  // Melody line: the top note of each occupied position. Rests (empty
  // positions) break melodic segments.
  size_t t = 0;
  while (t < columns.size()) {
    if (columns[t].empty()) { ++t; continue; }
    std::vector<MelodyNote> segment;
    size_t segEnd = t;
    while (segEnd < columns.size() && !columns[segEnd].empty()) {
      int idx = topNoteIndex(columns[segEnd]);
      const BoardNote& n = columns[segEnd][idx];
      segment.push_back({static_cast<int>(segEnd), idx, n.midi, n.pitchClass});
      ++segEnd;
    }
    // Greedy left-to-right, non-overlapping: at each start take the longest
    // qualifying window (arpeggio preferred on equal length).
    size_t i = 0;
    while (i < segment.size()) {
      PatternType arpType = PatternType::MajorArpeggio;
      int arpRoot = -1;
      int arpLen = longestArpeggioAt(segment, i, &arpType, &arpRoot);
      int runLen = longestScaleRunAt(segment, i);
      if (arpLen == 0 && runLen == 0) { ++i; continue; }
      HorizontalMatch h;
      int len;
      if (arpLen >= runLen) {
        h.type = arpType;
        h.rootPc = arpRoot;
        len = arpLen;
      } else {
        h.type = PatternType::ScaleRun;
        h.rootPc = -1;
        len = runLen;
      }
      h.startColumn = segment[i].column;
      h.endColumn = segment[i + len - 1].column;
      for (int k = 0; k < len; ++k)
        h.melody.push_back({segment[i + k].column, segment[i + k].noteIdx});
      analysis.horizontal.push_back(std::move(h));
      i += len;
    }
    t = segEnd;
  }

  // No melody double-dipping: a lone Single consumed by a horizontal Pattern
  // does not also score as a vertical Single.
  for (const auto& h : analysis.horizontal) {
    for (const auto& ref : h.melody) {
      if (columns[ref.column].size() == 1 && analysis.vertical[ref.column] &&
          analysis.vertical[ref.column]->type == PatternType::Single)
        analysis.vertical[ref.column].reset();
    }
  }
  return analysis;
}

bool triadCompletion(const std::vector<BoardNote>& stack, int* missingPc,
                     PatternType* outType, int* outRoot) {
  std::set<int> pcs;
  for (const auto& n : stack) pcs.insert(n.pitchClass);
  if (pcs.size() != 2) return false;
  for (const auto& f : chordFamilies()) {
    if (f.offsets.size() != 3) continue;  // triads only: the starter wheel
    for (int root = 0; root < 12; ++root) {
      std::set<int> required;
      for (int off : f.offsets) required.insert((root + off) % 12);
      bool contained = true;
      for (int pc : pcs)
        if (!required.count(pc)) { contained = false; break; }
      if (!contained) continue;
      for (int pc : required) {
        if (!pcs.count(pc)) {
          if (missingPc) *missingPc = pc;
          if (outType) *outType = f.type;
          if (outRoot) *outRoot = root;
          return true;
        }
      }
    }
  }
  return false;
}

std::vector<bool> clashFlags(const std::vector<BoardNote>& stack,
                             const std::vector<int>& scoringIdx) {
  std::set<int> scoringPcs;
  for (int i : scoringIdx) scoringPcs.insert(stack[i].pitchClass);
  std::set<int> pcs;
  for (const auto& n : stack) pcs.insert(n.pitchClass);
  std::vector<bool> flags(stack.size(), false);
  for (size_t i = 0; i < stack.size(); ++i) {
    int pc = stack[i].pitchClass;
    if (scoringPcs.count(pc)) continue;  // scoring notes never clash
    for (int other : pcs) {
      if (other == pc) continue;
      int d = std::abs(other - pc);
      d = std::min(d, 12 - d);
      if (d == 1) { flags[i] = true; break; }
    }
  }
  return flags;
}

int clashPairCount(const std::vector<BoardNote>& stack,
                   const std::vector<int>& scoringIdx) {
  std::set<int> scoringPcs;
  for (int i : scoringIdx) scoringPcs.insert(stack[i].pitchClass);
  std::set<int> pcs;
  for (const auto& n : stack) pcs.insert(n.pitchClass);
  int count = 0;
  for (int a : pcs) {
    for (int b : pcs) {
      if (a >= b) continue;
      int d = std::min(b - a, 12 - (b - a));
      if (d != 1) continue;
      if (scoringPcs.count(a) && scoringPcs.count(b)) continue;
      ++count;
    }
  }
  return count;
}

// ---------------------------------------------------------------------------
// Scoring
// ---------------------------------------------------------------------------

namespace {

void addEvent(ScoreBreakdown& bd, std::string label) {
  bd.events.push_back({std::move(label), bd.points, bd.mult});
}

int levelOf(const BoardScoreContext& ctx, PatternType t) {
  int idx = static_cast<int>(t);
  if (idx < 0 || idx >= static_cast<int>(ctx.patternLevels.size())) return 1;
  return std::max(1, ctx.patternLevels[idx]);
}

// One scored event's contribution, recorded so Looper can evaluate the first
// measure again (points and additive Mult re-added, xMult re-applied).
struct EventDelta {
  std::string label;
  long long points = 0;
  long long addMult = 0;
  long long multFactor = 1;
  bool inFirstMeasure = false;
};

}  // namespace

ScoreBreakdown scoreBoard(const BoardScoreContext& ctx) {
  ScoreBreakdown bd;
  const int perMeasure = std::max(1, ctx.config.positionsPerMeasure());
  std::vector<EventDelta> deltas;
  std::set<std::pair<int, int>> scoringSet;  // (column, note index)

  auto applyDelta = [&](const EventDelta& d) {
    bd.points += d.points;
    bd.mult += d.addMult;
    bd.mult *= d.multFactor;
  };

  // --- Vertical events, left to right ---
  for (const auto& optMatch : ctx.analysis.vertical) {
    if (!optMatch) continue;
    const VerticalMatch& m = *optMatch;
    const auto& stack = ctx.columns[m.column];
    const std::string beat = "Socket " + std::to_string(m.column + 1);

    // THE PURIST: sockets with only one distinct Color score zero.
    if (ctx.bossRule == BossRuleType::TheChoir) {
      std::set<int> pcs;
      for (const auto& n : stack) pcs.insert(n.pitchClass);
      if (pcs.size() == 1) {
        addEvent(bd, beat + ": THE PURIST stills it (one Color)");
        continue;
      }
    }

    EventDelta d;
    d.inFirstMeasure = m.column < perMeasure;
    const int level = levelOf(ctx, m.type);
    d.label = beat + ": " + patternDisplayName(m.type, m.rootPc) + " LV " +
              std::to_string(level);
    d.points += patternPointsAtLevel(m.type, level);
    d.addMult += patternMultAtLevel(m.type, level) - 1;

    // Scoring notes: card base Points (0 for plain cards) and bookkeeping.
    std::set<int> scoringPcs;
    int lowestIdx = m.scoringIdx.empty() ? -1 : m.scoringIdx[0];
    int lowestMidi = 1 << 20, highestMidi = -1;
    for (int i : m.scoringIdx) {
      const BoardNote& n = stack[i];
      scoringSet.insert({m.column, i});
      scoringPcs.insert(n.pitchClass);
      if (n.midi < lowestMidi) { lowestMidi = n.midi; lowestIdx = i; }
      highestMidi = std::max(highestMidi, n.midi);
      // Held tails keep forming harmony but pay their Points only once,
      // on the beat where the card actually lives.
      if (!n.muted && !n.sustainTail) d.points += n.basePoints;
    }

    // Range: register span of the Pattern, additive Points only.
    long long range = rangeBonusPoints(highestMidi - lowestMidi);
    if (range > 0) {
      d.points += range;
      d.label += "  [span +" + std::to_string(range) + "]";
    }
    bd.points += d.points;
    bd.mult += d.addMult;
    addEvent(bd, d.label);

    // Dissonance: non-scoring near-opposite Colors cost Points. Ugly
    // stacking is worse than useless - it is negative.
    {
      int clashes = clashPairCount(stack, m.scoringIdx);
      if (clashes > 0) {
        long long penalty = kClashPenalty * clashes;
        d.points -= penalty;
        bd.points -= penalty;
        addEvent(bd, "  Curdle: " + std::to_string(clashes) +
                         " clash(es), -" + std::to_string(penalty) +
                         " Points");
      }
    }

    // Note Effects (scoring, unmuted), additive.
    auto effectEvent = [&](long long pts, long long mult, std::string label) {
      d.points += pts;
      d.addMult += mult;
      bd.points += pts;
      bd.mult += mult;
      addEvent(bd, "  " + std::move(label));
    };
    for (int i : m.scoringIdx) {
      const BoardNote& n = stack[i];
      if (!n.effect || n.muted) continue;
      switch (*n.effect) {
        case NoteEffectType::ChordBonus:
          if (isChordPattern(m.type))
            effectEvent(15, 0, crystalName(n.midi) + " Bond: +15 Points");
          break;
        case NoteEffectType::RootBonus:
          if (isChordPattern(m.type) && i == lowestIdx)
            effectEvent(10, 0, crystalName(n.midi) + " Anchor: +10 Points");
          break;
        case NoteEffectType::SoloBonus:
          if (stack.size() == 1)
            effectEvent(0, 4, crystalName(n.midi) + " Lone: +4 Mult");
          break;
        default:
          break;
      }
    }

    // Instruments, additive, left to right.
    const int doubles = static_cast<int>(m.scoringIdx.size()) -
                        static_cast<int>(scoringPcs.size());
    for (InstrumentType inst : ctx.instruments) {
      switch (inst) {
        case InstrumentType::Piano: {
          ChordQuality q = chordQuality(m.type);
          if (q == ChordQuality::Major || q == ChordQuality::Minor)
            effectEvent(0, 4, "Prism: +4 Mult");
          break;
        }
        case InstrumentType::UprightBass:
          if (isChordPattern(m.type))
            effectEvent(10, 0, "Ballast: " + crystalName(lowestMidi) +
                                   " +10 Points");
          break;
        case InstrumentType::Octaver:
          if (isChordPattern(m.type) && doubles > 0)
            effectEvent(5LL * doubles, 0,
                        "Doubler: " + std::to_string(doubles) +
                            " doubled color(s), +" +
                            std::to_string(5 * doubles) + " Points");
          break;
        case InstrumentType::Minimalist:
          if (m.scoringIdx.size() <= 2)
            effectEvent(0, 8, "Lens: +8 Mult");
          break;
        case InstrumentType::GrandPiano:
          if (isChordPattern(m.type) && highestMidi - lowestMidi >= 24)
            effectEvent(0, 6, "Panorama: wide spread, +6 Mult");
          break;
        default:
          break;
      }
    }

    // Multiplicative: Organ.
    for (InstrumentType inst : ctx.instruments) {
      size_t realCards = 0;
      for (const auto& n2 : stack) realCards += !n2.sustainTail;
      if (inst == InstrumentType::Organ && realCards >= 6) {
        d.multFactor *= 2;
        bd.mult *= 2;
        addEvent(bd, "  Dynamo (" + std::to_string(stack.size()) +
                         " crystals): Mult x2");
      }
    }
    deltas.push_back(std::move(d));
  }

  // --- Horizontal events, left to right ---
  for (const auto& h : ctx.analysis.horizontal) {
    EventDelta d;
    d.inFirstMeasure = h.endColumn < perMeasure;
    const int level = levelOf(ctx, h.type);
    const int len = static_cast<int>(h.melody.size());
    d.label = "Sockets " + std::to_string(h.startColumn + 1) + "-" +
              std::to_string(h.endColumn + 1) + ": " +
              patternDisplayName(h.type, h.rootPc) + " LV " +
              std::to_string(level) + " (" + std::to_string(len) +
              " crystals)";
    d.points += patternPointsAtLevel(h.type, level) +
                horizontalLengthBonus(len);
    d.addMult += patternMultAtLevel(h.type, level) - 1;

    int lowest = 1 << 20, highest = -1;
    for (const auto& ref : h.melody) {
      scoringSet.insert({ref.column, ref.noteIdx});
      const BoardNote& n = ctx.columns[ref.column][ref.noteIdx];
      lowest = std::min(lowest, n.midi);
      highest = std::max(highest, n.midi);
    }
    long long range = rangeBonusPoints(highest - lowest);
    if (range > 0) {
      d.points += range;
      d.label += "  [span +" + std::to_string(range) + "]";
    }
    bd.points += d.points;
    bd.mult += d.addMult;
    addEvent(bd, d.label);

    auto effectEvent = [&](long long pts, long long mult, std::string label) {
      d.points += pts;
      d.addMult += mult;
      bd.points += pts;
      bd.mult += mult;
      addEvent(bd, "  " + std::move(label));
    };
    for (const auto& ref : h.melody) {
      const BoardNote& n = ctx.columns[ref.column][ref.noteIdx];
      if (n.effect && *n.effect == NoteEffectType::ArpeggioBonus && !n.muted)
        effectEvent(0, 2, crystalName(n.midi) + " Flow: +2 Mult");
    }
    for (InstrumentType inst : ctx.instruments) {
      if (inst == InstrumentType::Harp)
        effectEvent(0, 4, "Ripple: +4 Mult");
    }
    deltas.push_back(std::move(d));
  }

  // --- Arrangement bonus: harmony AND melody together ---
  {
    bool anyChord = false;
    for (const auto& v : ctx.analysis.vertical)
      if (v && isChordPattern(v->type)) anyChord = true;
    if (anyChord && !ctx.analysis.horizontal.empty()) {
      bd.points += kArrangementBonusPoints;
      bd.mult += kArrangementBonusMult;
      addEvent(bd, "Craft: a Blend plus a flow line, +" +
                       std::to_string(kArrangementBonusPoints) + " Points +" +
                       std::to_string(kArrangementBonusMult) + " Mult");
    }
  }

  // --- Song loop ------------------------------------------------------------
  // Four simple chords in this Blind's dealt Song Map are an actual
  // arrangement, not four unrelated green-card piles. Windows use logical
  // beats, so the reward naturally survives an Extra Measure and skips
  // half-beat spaces.
  {
    const int subdivisions = std::max(1, ctx.config.subdivisions);
    const int n = static_cast<int>(ctx.analysis.vertical.size());
    const int mapSize = static_cast<int>(ctx.songMap.size());
    // Intro Orders can be 1 or 2 steps; the pay scales so a full four-step
    // Order keeps its classic +20.
    const long long bonusPoints = 5LL * mapSize;
    for (int start = 0;
         mapSize > 0 && start + (mapSize - 1) * subdivisions < n;
         start += subdivisions) {
      bool isLoop = true;
      for (int step = 0; step < mapSize; ++step) {
        const auto& actual = ctx.analysis.vertical[start + step * subdivisions];
        const SongMapStep& expected = ctx.songMap[step];
        if (!actual || actual->rootPc != expected.rootPc ||
            chordQuality(actual->type) != chordQuality(expected.type)) {
          isLoop = false;
          break;
        }
      }
      if (!isLoop) continue;
      bd.points += bonusPoints;
      bd.mult += kSongLoopBonusMult;
      std::string where =
          mapSize == 1
              ? "socket " + std::to_string(start + 1)
              : "sockets " + std::to_string(start + 1) + "-" +
                    std::to_string(start + (mapSize - 1) * subdivisions + 1);
      addEvent(bd, "Full order, " + where + ", +" +
                       std::to_string(bonusPoints) + " Points +" +
                       std::to_string(kSongLoopBonusMult) + " Mult");
    }
  }

  // --- Looper: the first measure is evaluated again ---
  for (InstrumentType inst : ctx.instruments) {
    if (inst != InstrumentType::Looper) continue;
    for (const auto& d : deltas) {
      if (!d.inFirstMeasure) continue;
      applyDelta(d);
      addEvent(bd, "Looper: " + d.label + " again");
    }
  }

  bd.scoringNotes = static_cast<int>(scoringSet.size());
  bd.points = std::max<long long>(0, bd.points);
  bd.total = bd.points * bd.mult;
  addEvent(bd, "TOTAL: " + std::to_string(bd.points) + " x " +
                   std::to_string(bd.mult) + " = " + std::to_string(bd.total));
  return bd;
}

}  // namespace notehand

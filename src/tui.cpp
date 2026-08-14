#include "tui.hpp"

#include <curses.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "audio.hpp"
#include "content.hpp"
#include "game.hpp"
#include "music.hpp"
#include "theme.hpp"

namespace notehand {

namespace {

constexpr int kMinCols = 100;
constexpr int kMinRows = 30;

enum ColorPair {
  kPairHeader = 1,
  kPairSelected = 2,
  kPairScoring = 3,
  kPairDisabled = 4,
  kPairInstrument = 5,
  kPairWarning = 6,
  kPairStaged = 7,      // yellow foreground: staged-but-not-final, as a hue
  kPairColorBase = 10,  // 10..21: one pair per Color (pitch class)
};

int pairAttr(int pair, int fallback) {
  return has_colors() ? COLOR_PAIR(pair) : fallback;
}

// The attribute that paints a crystal in its wheel Color. This is the heart
// of the disguise: the hue itself teaches which crystals belong together.
int colorAttr(int pc) {
  if (!has_colors()) return A_BOLD;
  return COLOR_PAIR(kPairColorBase + (((pc % 12) + 12) % 12));
}

int colorAttrForMidi(int midi) { return colorAttr(((midi % 12) + 12) % 12); }

size_t displayWidth(const std::string& s);

// The countable hand ladder, like poker: SPARK < PAIR < TRIO < QUAD < QUINT
// < HEX < SEPT. The rank word alone tells you how strong a socket is; the
// mood word (Bright/Dusk/Bold...) is flavor on top.
std::string rankLabel(PatternType t) {
  switch (t) {
    case PatternType::Single: return "SPARK";
    case PatternType::Interval: return "PAIR";
    case PatternType::Unison: return "TWINS";
    case PatternType::PerfectFifth: return "RING";
    case PatternType::Octave: return "MIRROR";
    case PatternType::MajorArpeggio:
    case PatternType::MinorArpeggio: return "CASCADE";
    case PatternType::ScaleRun: return "STAIR";
    default: break;
  }
  for (const auto& f : chordFamilies()) {
    if (f.type != t) continue;
    switch (f.offsets.size()) {
      case 3: return "TRIO";
      case 4: return "QUAD";
      case 5: return "QUINT";
      case 6: return "HEX";
      default: return "SEPT";
    }
  }
  return "";
}

// The quiet truth: every Blend IS a chord and every crystal IS a note. A
// dim ♪ footnote carries the real name for whoever gets curious - one
// small grey clue at a time, never a lecture. Clever players can decode
// the entire disguise from these.
std::string musicalName(PatternType t, int rootPc) {
  const std::string root = rootPc >= 0 ? pitchClassName(rootPc) : "";
  switch (t) {
    case PatternType::Single: return root;
    case PatternType::Interval: return "an interval";
    case PatternType::Unison: return "a unison";
    case PatternType::PerfectFifth: return "a perfect fifth";
    case PatternType::Octave: return "an octave";
    case PatternType::MajorArpeggio: return root + " arpeggio";
    case PatternType::MinorArpeggio: return root + "m arpeggio";
    case PatternType::ScaleRun: return "a scale run";
    case PatternType::MajorTriad: return root;
    case PatternType::MinorTriad: return root + "m";
    case PatternType::DiminishedTriad: return root + "dim";
    case PatternType::AugmentedTriad: return root + "aug";
    case PatternType::Sus2Triad: return root + "sus2";
    case PatternType::Sus4Triad: return root + "sus4";
    case PatternType::DominantSeventh: return root + "7";
    case PatternType::MajorSeventh: return root + "maj7";
    case PatternType::MinorSeventh: return root + "m7";
    case PatternType::DiminishedSeventh: return root + "dim7";
    case PatternType::HalfDiminishedSeventh: return root + "m7b5";
    case PatternType::MinorMajorSeventh: return root + "mMaj7";
    case PatternType::MajorSixth: return root + "6";
    case PatternType::MinorSixth: return root + "m6";
    case PatternType::DominantNinth: return root + "9";
    case PatternType::MajorNinth: return root + "maj9";
    case PatternType::MinorNinth: return root + "m9";
    case PatternType::DominantEleventh: return root + "11";
    case PatternType::MajorEleventh: return root + "maj11";
    case PatternType::MinorEleventh: return root + "m11";
    case PatternType::DominantThirteenth: return root + "13";
    case PatternType::MajorThirteenth: return root + "maj13";
    case PatternType::MinorThirteenth: return root + "m13";
    default: return "";
  }
}

// Rainbows are the game's celebration language: all twelve hues in wheel
// order. A rule frames a screen; rainbow text marks something amazing.
void drawRainbowRule(int y, int x, int w) {
  for (int i = 0; i < w; ++i) {
    attron(colorAttr(wheelPc((i / 3) % 12)) | A_BOLD);
    mvaddstr(y, x + i, "━");
    attroff(colorAttr(wheelPc((i / 3) % 12)) | A_BOLD);
  }
}

void drawRainbowText(int y, int x, const std::string& text) {
  int hue = 0;
  size_t b = 0;
  while (b < text.size()) {
    unsigned char c = text[b];
    size_t len = 1;
    if (c & 0x80) {
      if ((c & 0xE0) == 0xC0) len = 2;
      else if ((c & 0xF0) == 0xE0) len = 3;
      else len = 4;
    }
    std::string ch = text.substr(b, len);
    if (ch != " ") {
      attron(colorAttr(wheelPc(hue % 12)) | A_BOLD);
      mvaddstr(y, x, ch.c_str());
      attroff(colorAttr(wheelPc(hue % 12)) | A_BOLD);
      ++hue;
    } else {
      mvaddstr(y, x, " ");
    }
    x += 1;
    b += len;
  }
}

// Ways to grow a blend by exactly one Color: every family one step larger
// whose recipe contains the current one. Data-driven, so new families join
// the suggestions automatically.
std::vector<std::pair<int, PatternType>> growthOptions(PatternType t,
                                                       int root) {
  std::vector<std::pair<int, PatternType>> out;
  const ChordFamilyDefinition* cur = nullptr;
  for (const auto& f : chordFamilies())
    if (f.type == t) { cur = &f; break; }
  if (!cur) return out;
  for (const auto& f : chordFamilies()) {
    if (f.offsets.size() != cur->offsets.size() + 1) continue;
    bool super = true;
    for (int off : cur->offsets)
      if (std::find(f.offsets.begin(), f.offsets.end(), off) ==
          f.offsets.end()) {
        super = false;
        break;
      }
    if (!super) continue;
    for (int off : f.offsets)
      if (std::find(cur->offsets.begin(), cur->offsets.end(), off) ==
          cur->offsets.end())
        out.push_back({(root + off) % 12, f.type});
  }
  return out;
}

// Draws text at (y, x), painting every word that names a wheel Color in that
// Color's own hue. Recipes explain themselves this way: the words ARE the
// swatches. Returns the column just past the text.
int drawColorWords(int y, int x, const std::string& text) {
  size_t i = 0;
  while (i < text.size()) {
    if (text[i] == ' ') {
      mvaddch(y, x++, ' ');
      ++i;
      continue;
    }
    size_t j = i;
    while (j < text.size() && text[j] != ' ') ++j;
    std::string word = text.substr(i, j - i);
    int pc = -1;
    for (int pos = 0; pos < 12; ++pos) {
      const std::string name = colorName(wheelPc(pos));
      if (word.size() >= name.size() &&
          word.compare(0, name.size(), name) == 0 &&
          (word.size() == name.size() ||
           !std::isalpha(static_cast<unsigned char>(word[name.size()])))) {
        pc = wheelPc(pos);
        break;
      }
    }
    if (pc >= 0) attron(colorAttr(pc) | A_BOLD);
    mvaddstr(y, x, word.c_str());
    if (pc >= 0) attroff(colorAttr(pc) | A_BOLD);
    x += static_cast<int>(displayWidth(word));
    i = j;
  }
  return x;
}

// Display-column width of a UTF-8 string (all glyphs used here are 1 column).
size_t displayWidth(const std::string& s) {
  size_t w = 0;
  for (unsigned char c : s)
    if ((c & 0xC0) != 0x80) ++w;
  return w;
}

// Truncates to `width` display columns (at codepoint boundaries) and pads
// with spaces. UTF-8 aware, unlike a plain resize.
std::string fit(std::string s, size_t width) {
  size_t w = 0, bytes = 0;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    size_t len = 1;
    if (c & 0x80) {
      if ((c & 0xE0) == 0xC0) len = 2;
      else if ((c & 0xF0) == 0xE0) len = 3;
      else len = 4;
    }
    if (w + 1 > width) break;
    w += 1;
    i += len;
    bytes = i;
  }
  s.resize(bytes);
  s.append(width - w, ' ');
  return s;
}

// Cosmetic pass for display strings: real sharps and arrows.
std::string pretty(std::string s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '#') {
      out += "♯";  // sharp sign
    } else if (s[i] == '-' && i + 1 < s.size() && s[i + 1] == '>') {
      out += "→";  // right arrow
      ++i;
    } else {
      out += s[i];
    }
  }
  return out;
}

std::string cardLabel(const NoteCard& card) {
  std::string label = crystalShort(card.midi());
  if (card.effect)
    label += " " + std::string(noteEffectDefinition(*card.effect).shortLabel);
  if (card.basePoints > 0) label += "+" + std::to_string(card.basePoints);
  return label;
}

std::string withArticle(const std::string& name) {
  static const std::string vowels = "AEIOU";
  bool an = !name.empty() && vowels.find(name[0]) != std::string::npos;
  return (an ? "an " : "a ") + name;
}

std::string degreeJob(int rootPc) {
  switch ((rootPc % 12 + 12) % 12) {
    case 0: return "HOME";
    case 2: return "STEP OUT";
    case 4: return "LIFT";
    case 5: return "OPEN";
    case 7: return "TENSION";
    case 9: return "SOFT TURN";
    case 11: return "PULL";
    default: return "WILD";
  }
}

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int mx, int my) const {
    return mx >= x && mx < x + w && my >= y && my < y + h;
  }
};

struct ButtonHit {
  Rect r;
  int key = 0;
};

// One display cell of a board stack.
struct DisplayNote {
  int midi = 0;
  int mergedIdx = 0;  // index into the merged (unsorted) column
  bool staged = false;
  bool muted = false;
  bool scoring = false;
  bool clash = false;  // harsh non-scoring semitone: costs Points
  bool tail = false;   // a held continuation from an earlier beat
};

std::vector<std::string> wrapText(const std::string& text, size_t width) {
  std::vector<std::string> lines;
  std::string rest = text;
  while (!rest.empty()) {
    if (rest.size() <= width) {
      lines.push_back(rest);
      break;
    }
    size_t cut = rest.rfind(' ', width);
    if (cut == std::string::npos || cut < width / 3) cut = width;
    lines.push_back(rest.substr(0, cut));
    rest.erase(0, cut);
    while (!rest.empty() && rest.front() == ' ') rest.erase(0, 1);
  }
  return lines;
}

int clampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

using Clock = std::chrono::steady_clock;

// ---------------------------------------------------------------------------
// Application
// ---------------------------------------------------------------------------

class App {
 public:
  explicit App(const AppOptions& opts) : opts_(opts) {
    if (opts.seedProvided) {
      baseSeed_ = opts.seed;
    } else {
      std::random_device rd;
      baseSeed_ = (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
    }
  }

  int run() {
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    if (has_colors()) {
      start_color();
      use_default_colors();
      init_pair(kPairHeader, COLOR_BLACK, COLOR_CYAN);
      init_pair(kPairSelected, COLOR_BLACK, COLOR_YELLOW);
      init_pair(kPairScoring, COLOR_GREEN, -1);
      init_pair(kPairDisabled, COLOR_BLUE, -1);
      init_pair(kPairInstrument, COLOR_MAGENTA, -1);
      init_pair(kPairWarning, COLOR_RED, -1);
      init_pair(kPairStaged, COLOR_YELLOW, -1);
      // One pair per crystal Color. On 256-color terminals the twelve hues
      // step around the wheel; on 8-color terminals they collapse to the
      // nearest basic color (still distinct enough to group by).
      for (int pc = 0; pc < 12; ++pc) {
        int fg = COLORS >= 256 ? colorXterm256(pc) : colorCurses8(pc);
        init_pair(kPairColorBase + pc, fg, -1);
      }
    }

    // Mouse: clicks and drags via ncurses; any-motion tracking (for hover)
    // is requested directly - harmless where unsupported, and the keyboard
    // always remains fully functional.
    mouseinterval(0);
    mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, nullptr);
    std::fputs("\033[?1003h", stdout);
    std::fflush(stdout);

    if (audio_.init()) {
      audio_.setMuted(opts_.mute);
    } else {
      audioFailed_ = true;
      audio_.setMuted(true);
    }

    ScreenType screen = ScreenType::MainMenu;
    bool quit = false;
    while (!quit) {
      switch (screen) {
        case ScreenType::MainMenu: {
          int choice = screenMainMenu();
          if (choice == 0) {
            // One journey: music from scratch, then the screen tour and a
            // guided Ante on the real board.
            if (screenLessons()) {
              startTutorial();
              screen = ScreenType::Blind;
            } else {
              screen = ScreenType::MainMenu;
            }
          } else if (choice == 1) {
            tutorial_ = false;
            walkStep_ = -1;
            startRun();
            screen = ScreenType::Blind;
          } else if (choice == 2) {
            screenSongbook();
            screen = ScreenType::MainMenu;
          } else {
            quit = true;
          }
          break;
        }
        case ScreenType::HowToPlay:
          screenHowToPlay();
          screen = ScreenType::MainMenu;
          break;
        case ScreenType::Blind: {
          BlindOutcome outcome = playBlind();
          if (outcome == BlindOutcome::Cleared)
            screen = ScreenType::BlindResult;
          else if (outcome == BlindOutcome::Failed)
            screen = ScreenType::Defeat;
          else if (outcome == BlindOutcome::ToMenu) {
            tutorial_ = false;
            walkStep_ = -1;
            screen = ScreenType::MainMenu;
          } else {
            quit = true;
          }
          break;
        }
        case ScreenType::BlindResult:
          screenBlindResult();
          if (tutorial_ && game_->blind.type == BlindType::Boss) {
            tutorial_ = false;
            screen = ScreenType::MainMenu;
          } else {
            screen = game_->isFinalBlind() ? ScreenType::Victory
                                           : ScreenType::Audition;
          }
          break;
        case ScreenType::Audition:
          screenAudition();
          game_->generateShop();
          screen = ScreenType::Shop;
          break;
        case ScreenType::Shop:
          screenShop();
          game_->advanceBlind();
          game_->startBlind();
          if (tutorial_) {
            ++tutorialBlindIndex_;
            tutorialStep_ = 0;
            tutorialChordReady_ = false;
            applyTutorialTuning();
          }
          pushLog(std::string("Ante ") + std::to_string(game_->run.ante) +
                  ", " + blindName(game_->blind.type) + ". Target " +
                  std::to_string(game_->blind.target) + ". Rack cleared.");
          pushLog("ORDER " + game_->blind.songMapName + ": " +
                  songMapText(game_->blind.songMap) +
                  ". Follow GREEN NEXT, not AMBER EXTRA.");
          announceBoss();
          screen = ScreenType::Blind;
          break;
        case ScreenType::Victory:
          screenRunSummary(true);
          screen = ScreenType::MainMenu;
          break;
        case ScreenType::Defeat:
          screenRunSummary(false);
          screen = ScreenType::MainMenu;
          break;
        default:
          quit = true;
          break;
      }
    }

    audio_.shutdown();
    endwin();
    std::fputs("\033[?1003l", stdout);  // stop any-motion tracking
    std::fflush(stdout);
    return 0;
  }

 private:
  enum class BlindOutcome { Cleared, Failed, ToMenu, QuitApp };
  enum class Hover { None, Card, Note, Inst, Column, Word, Score, Term };

  AppOptions opts_;
  std::uint64_t baseSeed_ = 0;
  std::uint64_t runSeed_ = 0;
  int runsStarted_ = 0;
  bool audioFailed_ = false;
  AudioEngine audio_;
  std::unique_ptr<Game> game_;
  struct Recording {
    std::string title;
    std::string mapName;
    std::vector<std::vector<int>> midis;
    long long score = 0;
    int bpm = 78;
    int subdivisions = 1;
  };
  std::vector<Recording> recordings_;

  // Blind screen state
  int handCursor_ = 0;
  int columnCursor_ = 0;
  int bpm_ = 78;
  static constexpr int kMinBpm = 60;
  static constexpr int kMaxBpm = 110;
  int hintLevel_ = 0;  // progressive hint disclosure; resets when the hand changes
  std::vector<Placement> staged_;
  // Mouse multi-select: clicked cards "raise" (◉); a drag of any raised
  // card moves the whole set, and Discard acts on it. Hand indices - must
  // be cleared whenever the hand mutates.
  std::set<int> raised_;
  std::deque<std::string> log_;
  bool showLog_ = false;  // full history is opt-in; one notice line otherwise
  std::string tip_;             // always-on contextual coaching line
  bool tipDirty_ = true;        // recompute after any board/hand change
  long long projectedPrev_ = -1;
  long long projectedDelta_ = 0;

  // Hit regions, rebuilt on every draw of the blind screen.
  struct HandHit {
    Rect r;
    int handIndex = 0;
  };
  std::vector<HandHit> handRects_;
  std::vector<Rect> columnRects_;
  struct NoteHit {
    Rect r;
    int column = 0;
    int mergedIdx = 0;
    int midi = 0;
    bool staged = false;
  };
  std::vector<NoteHit> noteHits_;
  struct InstHit {
    Rect r;
    InstrumentType type = InstrumentType::Piano;
  };
  std::vector<InstHit> instHits_;
  std::vector<ButtonHit> blindButtons_;
  Rect bpmSlider_;

  // --- First-time walkthrough: spotlights each UI element, then waits for
  // the player's first real actions, one at a time. -1 = off.
  int walkStep_ = -1;
  int walkAnchor_ = 0;
  bool walkVPressed_ = false;
  Rect boardRect_, rollRect_, estimateRect_;

  enum WalkCond {
    kWalkNone = 0,   // tour: any key advances
    kWalkRight,      // player changed the selected key
    kWalkStage,      // player staged a key
    kWalkUnstage,    // player took it back
    kWalkChord,      // the first guided chord locked in
    kWalkHear,       // player pressed V
  };
  enum WalkRegion {
    kRegNone = 0, kRegHeader, kRegInfo, kRegBoard, kRegRoll,
    kRegEstimate, kRegTempo, kRegButtons,
  };
  struct WalkStep {
    int region;
    int cond;
    const char* a;
    const char* b;
  };
  static const std::vector<WalkStep>& walkSteps() {
    static const std::vector<WalkStep> steps = {
        {kRegNone, kWalkNone,
         "Welcome! CHROMA is a crystal-craft game: you socket colored "
         "crystals into a machine and get scored for what you build.",
         "I'll point at each part of the screen first. Press any key for "
         "the next tip."},
        {kRegHeader, kWalkNone,
         "THE TOP BAR - your progress: the ANTE (round), the BLIND (level), "
         "the TARGET score you must beat, and your money ($).",
         ""},
        {kRegBoard, kWalkNone,
         "THE RACK - the machine's firing line. It starts with a single "
         "socket; bigger orders bring more. Crystals stacked in one socket "
         "fire together.",
         "The strip under each socket fills with the mixed hue you are "
         "making - the finished piece is a sequence of light."},
        {kRegRoll, kWalkNone,
         "YOUR CRYSTALS - the hand you drew, laid out from deepest hum to "
         "keenest. Every crystal has a COLOR and a SIZE.",
         "GREEN-marked crystals are the ones the bench suggests right now."},
        {kRegInfo, kWalkNone,
         "TURNS and DISCARDS - each Blind gives you 4 Turns to socket "
         "crystals (up to 5 per Turn) and 3 Discards to swap ones you "
         "don't like.",
         ""},
        {kRegEstimate, kWalkNone,
         "THE SCORE BAR - green is banked, yellow is what your staged "
         "crystals would add, and the notch is the target.",
         "It updates with every crystal you touch."},
        {kRegButtons, kWalkNone,
         "THE BUTTONS - everything is clickable down here too. And you can "
         "HOVER anything on screen for an explanation.",
         ""},
        {kRegRoll, kWalkRight,
         "Your turn. Press RIGHT ARROW (or click a crystal) to pick a "
         "different one. Every crystal hums when touched.",
         ""},
        {kRegBoard, kWalkStage,
         "Press SPACE (or drag the crystal onto socket 1) to STAGE it "
         "there.",
         "Staged crystals are YELLOW: placed, but not final."},
        {kRegBoard, kWalkUnstage,
         "Changed your mind? Press U (or click the yellow crystal) to take "
         "it back into your hand.",
         ""},
        {kRegBoard, kWalkChord,
         "Now build something real: put the three GREEN crystals together "
         "in socket 1.",
         "The moment the Blend is complete it locks in and glows."},
        {kRegButtons, kWalkHear,
         "That was your first Blend! Press V (or click Test) to fire the "
         "whole Rack and hear it.",
         ""},
        {kRegNone, kWalkNone,
         "That's the loop: pick crystals, stage them, complete Blends, "
         "IGNITE when the estimate beats the target.",
         "From here follow the green crystals to finish this Ante. ? "
         "hints, H opens the Blend Book, W the Hue Wheel. Go make "
         "something!"},
    };
    return steps;
  }

  void advanceWalk() {
    ++walkStep_;
    if (walkStep_ >= static_cast<int>(walkSteps().size())) {
      walkStep_ = -1;
      return;
    }
    walkAnchor_ = handCursor_;
    walkVPressed_ = false;
  }

  void checkWalk() {
    if (walkStep_ < 0) return;
    const WalkStep& st = walkSteps()[walkStep_];
    bool done = false;
    switch (st.cond) {
      case kWalkRight: done = handCursor_ != walkAnchor_; break;
      case kWalkStage: done = !staged_.empty(); break;
      case kWalkUnstage: done = staged_.empty(); break;
      case kWalkChord: done = tutorialStep_ >= 1; break;
      case kWalkHear: done = walkVPressed_; break;
      default: return;  // tour steps advance on key press
    }
    if (done) advanceWalk();
  }

  Rect walkRegionRect(int region) const {
    auto bounds = [](const std::vector<Rect>& rects) {
      Rect r{9999, 9999, 0, 0};
      int x2 = 0, y2 = 0;
      for (const auto& e : rects) {
        r.x = std::min(r.x, e.x);
        r.y = std::min(r.y, e.y);
        x2 = std::max(x2, e.x + e.w);
        y2 = std::max(y2, e.y + e.h);
      }
      r.w = x2 - r.x;
      r.h = y2 - r.y;
      return r;
    };
    switch (region) {
      case kRegHeader: return {0, 0, COLS, 1};
      case kRegInfo: return {0, 1, COLS, 1};
      case kRegBoard: return boardRect_;
      case kRegRoll: return rollRect_;
      case kRegEstimate: return estimateRect_;
      case kRegTempo: return {0, 0, 0, 0};  // the pace slider is retired
      case kRegButtons: return {0, LINES - 1, COLS, 1};
      default: return {0, 0, 0, 0};
    }
    (void)bounds;
  }

  void drawWalkOverlay() {
    if (walkStep_ < 0) return;
    const WalkStep& st = walkSteps()[walkStep_];
    // Spotlight the region with a heavy border.
    Rect r = walkRegionRect(st.region);
    if (r.w > 0 && r.h > 0) {
      int x1 = std::max(0, r.x - 1), y1 = std::max(1, r.y - 1);
      int x2 = std::min(COLS - 1, r.x + r.w), y2 = std::min(LINES - 1, r.y + r.h);
      attron(pairAttr(kPairWarning, A_BOLD));
      for (int x = x1; x <= x2; ++x) {
        mvaddstr(y1, x, "━");
        mvaddstr(y2, x, "━");
      }
      for (int y = y1; y <= y2; ++y) {
        mvaddstr(y, x1, "┃");
        mvaddstr(y, x2, "┃");
      }
      mvaddstr(y1, x1, "┏");
      mvaddstr(y1, x2, "┓");
      mvaddstr(y2, x1, "┗");
      mvaddstr(y2, x2, "┛");
      attroff(pairAttr(kPairWarning, A_BOLD));
    }
    // Instruction panel, placed away from the spotlight.
    const int innerW = std::min(72, COLS - 10);
    std::vector<std::string> lines;
    for (auto& l : wrapText(pretty(st.a), innerW)) lines.push_back(l);
    if (st.b && *st.b)
      for (auto& l : wrapText(pretty(st.b), innerW)) lines.push_back(l);
    std::string footer =
        st.cond == kWalkNone
            ? "press any key to continue · step " +
                  std::to_string(walkStep_ + 1) + "/" +
                  std::to_string(walkSteps().size())
            : "do it to continue · step " + std::to_string(walkStep_ + 1) +
                  "/" + std::to_string(walkSteps().size());
    int w = static_cast<int>(footer.size());
    for (const auto& l : lines)
      w = std::max(w, static_cast<int>(displayWidth(l)));
    w += 4;
    int h = static_cast<int>(lines.size()) + 3;
    bool spotTop = r.h > 0 && (r.y + r.h / 2) < LINES / 2;
    int py = spotTop ? LINES - 3 - h : 2;
    if (st.region == kRegNone) py = (LINES - h) / 2;
    int px = (COLS - w) / 2;
    attron(pairAttr(kPairSelected, A_REVERSE));
    for (int i = 0; i < h; ++i) mvaddstr(py + i, px, fit(" ", w).c_str());
    mvaddstr(py, px, fit(" TUTORIAL", w).c_str());
    for (size_t i = 0; i < lines.size(); ++i)
      mvaddstr(py + 1 + static_cast<int>(i), px,
               fit("  " + lines[i], w).c_str());
    mvaddstr(py + h - 1, px, fit("  " + footer, w).c_str());
    attroff(pairAttr(kPairSelected, A_REVERSE));
  }

  // Hover and drag state (mouse).
  Hover hover_ = Hover::None;
  int hoverPc_ = -1;                 // Hover::Word: which Color
  std::string hoverTermKey_;         // Hover::Term: which jargon word
  ScoreBreakdown lastProjected_;     // Hover::Score: the itemized why
  // Every piece of jargon on screen registers here: hovering ANY term a
  // brand-new player might not know opens a plain-speech explainer.
  std::vector<std::pair<Rect, std::string>> termHits_;
  // Every Color word drawn as UI (Order line, recipe chips, draw widget)
  // registers a hit region here, so hovering ANY color name teaches it.
  std::vector<std::pair<Rect, int>> colorWordHits_;
  int hoverCard_ = -1;
  NoteHit hoverNote_{};
  InstrumentType hoverInst_ = InstrumentType::Piano;
  int hoverColumn_ = -1;
  int mouseX_ = -1, mouseY_ = -1;
  int dragCard_ = -1;        // hand card being dragged
  int dragPlacement_ = -1;   // index into staged_ being dragged between beats
  bool dragCommitted_ = false;  // pressed a locked (committed) board note
  bool dragMoved_ = false;
  int lastClickColumn_ = -1;
  Clock::time_point lastClickTime_{};
  int shopClickIdx_ = -1;
  Clock::time_point shopClickTime_{};

  // Tutorial state.
  bool tutorial_ = false;
  int tutorialBlindIndex_ = 0;  // Small, Big, then Boss: one guided Ante
  int tutorialStep_ = 0;
  bool tutorialChordReady_ = false;
  bool drumsOn_ = true;

  // Cached analysis of the current merged board, for hover panels.
  BoardColumns lastMerged_;
  BoardAnalysis lastAnalysis_;
  Game::BoardHint assistHint_;
  std::vector<BoardPlan> assistPlans_;
  std::string plannerInputKey_;
  // The Board always owns the visual centre of the terminal.  On especially
  // wide layouts the solver may occupy unused margin beside it, never a
  // reserved column that shifts the whole game to one side.
  int boardLeft_ = 0;
  int boardRight_ = 0;

  int errStreak_ = 0;

  // Dynamically allocated color pairs for mixed glow hues (bg-colored).
  std::map<int, int> glowPairs_;
  int nextGlowPair_ = 30;

  int glowPairFor(int termColor) {
    if (!has_colors()) return -1;
    auto it = glowPairs_.find(termColor);
    if (it != glowPairs_.end()) return it->second;
    if (nextGlowPair_ >= std::min(250, static_cast<int>(COLOR_PAIRS) - 1))
      return -1;
    init_pair(nextGlowPair_, COLOR_BLACK, termColor);
    glowPairs_[termColor] = nextGlowPair_;
    return nextGlowPair_++;
  }

  // The attribute that paints a socket's ACTUAL mixed hue: circular mean of
  // its Colors on the wheel. Coherent sets glow vivid; clashing sets go
  // murky grey - the score's opinion, rendered as light.
  int glowAttrFor(const std::vector<int>& pcs) {
    double strength = 0.0;
    double hue = mixHue(pcs, &strength);
    int termColor = (has_colors() && COLORS >= 256)
                        ? hueToXterm256(hue, strength)
                        : hueToCurses8(hue);
    int pair = glowPairFor(termColor);
    return pair > 0 ? COLOR_PAIR(pair) : A_REVERSE;
  }

  // The glow strip's texture: blends of 4+ Colors carry dots, denser as the
  // recipe grows, so rich blends read differently from simple ones even in
  // similar hues. An optional label ("TRIO 15") sits centered on the bar:
  // the socket's hand rank, readable directly on its mixed hue.
  static std::string glowBar(int width, int colorCount,
                             std::string label = "") {
    if (static_cast<int>(displayWidth(label)) > width)
      label = fit(label, width);
    const int lw = static_cast<int>(displayWidth(label));
    const int lpad = (width - lw) / 2;
    auto dot = [&](int i) -> const char* {
      if (colorCount >= 6 && i % 2 == 0) return "•";
      if (colorCount == 5 && i % 2 == 1) return "·";
      if (colorCount == 4 && i % 3 == 1) return "·";
      return " ";
    };
    std::string s;
    for (int i = 0; i < lpad; ++i) s += dot(i);
    s += label;
    for (int i = lpad + lw; i < width; ++i) s += dot(i);
    return s;
  }

  // Instant verdict on the last action, shown big under the Rack: green for
  // "you made something better", red for "that did nothing / hurt". This is
  // the you-can-feel-it feedback loop: every touch gets judged immediately.
  std::string popText_;
  int popAttr_ = 0;
  bool popRainbow_ = false;
  Clock::time_point popTime_{};
  void setPop(const std::string& text, int attr) {
    popText_ = text;
    popAttr_ = attr;
    popRainbow_ = false;
    popTime_ = Clock::now();
  }
  // For the amazing moments only: the verdict wears all twelve hues.
  void setPopRainbow(const std::string& text) {
    setPop(text, 0);
    popRainbow_ = true;
  }
  void clearPop() { popText_.clear(); }

  // getch that survives EOF / repeated ERR (e.g. lost input stream) instead
  // of busy-looping: after a sustained streak it quits gracefully via 'q'.
  int readKey() {
    int ch = getch();
    if (ch == ERR) {
      if (++errStreak_ > 100) return 'q';
      napms(10);
      return KEY_RESIZE;
    }
    errStreak_ = 0;
    return ch;
  }

  // --- generic helpers -----------------------------------------------------

  void startRun() {
    runSeed_ = opts_.seedProvided
                   ? baseSeed_
                   : baseSeed_ + static_cast<std::uint64_t>(runsStarted_);
    ++runsStarted_;
    game_ = std::make_unique<Game>(runSeed_);
    game_->startBlind();
    bpm_ = 78;
    resetBlindUiState();
    log_.clear();
    pushLog("Run started. Seed " + std::to_string(runSeed_) + ".");
    pushLog("ORDER " + game_->blind.songMapName + ": " +
            songMapText(game_->blind.songMap) +
            ". Build it with the green NEXT crystals; a complete Order "
            "pays bonus Points and +1 Mult.");
    announceBoss();
  }

  void resetBlindUiState() {
    handCursor_ = 0;
    columnCursor_ = 0;
    hintLevel_ = 0;
    staged_.clear();
    raised_.clear();
    dragCard_ = -1;
    dragMoved_ = false;
    hover_ = Hover::None;
    dragPlacement_ = -1;
    dragCommitted_ = false;
    tipDirty_ = true;
    projectedPrev_ = -1;
    projectedDelta_ = 0;
    plannerInputKey_.clear();
  }

  // The physical hand stays in game order, but people read a keyboard from
  // low to high. This mapping keeps drawing, mouse input and arrow movement
  // in that same musical order without changing game-state indices.
  std::vector<int> orderedHandIndices() const {
    std::vector<int> indices;
    if (!game_) return indices;
    for (int i = 0; i < static_cast<int>(game_->blind.hand.size()); ++i)
      indices.push_back(i);
    std::stable_sort(indices.begin(), indices.end(), [&](int a, int b) {
      const auto& hand = game_->blind.hand;
      if (hand[a].midi() != hand[b].midi()) return hand[a].midi() < hand[b].midi();
      return hand[a].id < hand[b].id;
    });
    return indices;
  }

  void moveHand(int direction) {
    auto order = orderedHandIndices();
    auto it = std::find(order.begin(), order.end(), handCursor_);
    if (it == order.end() || order.empty()) return;
    int pos = static_cast<int>(it - order.begin());
    pos = clampInt(pos + direction, 0, static_cast<int>(order.size()) - 1);
    handCursor_ = order[pos];
  }

  void changeTempo(int delta) {
    int before = bpm_;
    bpm_ = clampInt(bpm_ + delta, kMinBpm, kMaxBpm);
    if (bpm_ != before)
      pushLog("Pace adjusted. Test (V) to feel the new firing speed.");
  }

  int songLoopsNeeded(long long target) const {
    // One loop: 80 Points x 2 Mult = 160. Each additional measure repeats
    // the map and adds both another 80 Points and another Mult.
    for (int loops = 1; loops <= 8; ++loops)
      if (80LL * loops * (loops + 1) >= target) return loops;
    return 8;
  }

  std::string bossPlanText() const {
    const int loops = songLoopsNeeded(game_->blind.target);
    return "BOSS PLAN: fill this Order " + std::to_string(loops) +
           (loops == 1 ? " time" : " times") + " (" +
           std::to_string(loops) + " panel" + (loops == 1 ? "" : "s") +
           "). Expected order score: " +
           std::to_string(80LL * loops * (loops + 1)) + ".";
  }

  // The guided ante teaches the dealt Order one step at a time; with the
  // Ante 1 on-ramp that is one blend, then two, then the full four.
  int tutorialStepsTotal() const {
    return game_ ? static_cast<int>(game_->blind.songMap.size()) : 0;
  }

  std::string tutorialTipText() {
    const auto& blind = game_->blind;
    const std::string chapter = "GUIDED ANTE " +
                                std::to_string(tutorialBlindIndex_ + 1) +
                                "/3 · " + blindName(blind.type) + ": ";
    if (tutorialStep_ >= tutorialStepsTotal())
      return chapter + "the Order is complete. Press IGNITE (Enter) to fire "
                       "the Rack and score it as one piece.";
    const SongMapStep& step = blind.songMap[tutorialStep_];
    if (tutorialChordReady_)
      return chapter + "great set. Press PLACE (P) to lock it into socket " +
             std::to_string(tutorialStep_ + 1) + ".";
    return chapter + "socket " + std::to_string(tutorialStep_ + 1) +
           " wants the " + degreeJob(step.rootPc) +
           " blend. Stack its green crystals together (" +
           colorRecipe(step.type, step.rootPc) + ").";
  }

  // The guided ante is a promise: following the Order exactly clears each
  // Blind. Its targets are pinned to the Order's exact yield - (trio+bonus)
  // x2 = 40, then 80, then 160 - so the training wheels can never lie, no
  // matter how the real game's targets are tuned. The Boss rule is forced
  // to THE LIMIT, the one rule that can never block the Order.
  void applyTutorialTuning() {
    if (!tutorial_ || !game_) return;
    auto& blind = game_->blind;
    switch (blind.type) {
      case BlindType::Small: blind.target = 40; break;
      case BlindType::Big: blind.target = 80; break;
      case BlindType::Boss: blind.target = 160; break;
    }
    if (blind.type == BlindType::Boss) {
      blind.bossRule = BossRuleType::TheTrio;
      blind.mutedPc = -1;
      blind.disabledFrom = -1;
    }
  }

  void startTutorial() {
    runSeed_ = 777;
    game_ = std::make_unique<Game>(777);
    game_->startBlind();
    tutorial_ = true;
    applyTutorialTuning();
    tutorialBlindIndex_ = 0;
    tutorialStep_ = 0;
    tutorialChordReady_ = false;
    walkStep_ = 0;
    walkVPressed_ = false;
    bpm_ = 92;
    resetBlindUiState();
    log_.clear();
    pushLog("GUIDED ANTE: play Small, Big, and Boss Blinds with training "
            "wheels.");
    pushLog("The Order grows with you: one blend, then a two-step "
            "sequence, then the full four. Follow the green crystals.");
    pushLog("Markers: GREEN = use now · AMBER = optional extra · YELLOW = "
            "staged, not placed yet · DIM = won't score.");
  }

  // Checks the current step's chord; auto-commits and advances when built.
  void tutorialUpdate() {
    if (!tutorial_ || tutorialStep_ >= tutorialStepsTotal()) return;
    const SongMapStep& st = game_->blind.songMap[tutorialStep_];
    const int column = tutorialStep_ *
                       std::max(1, game_->run.boardConfig.subdivisions);
    BoardColumns merged = game_->boardColumns(staged_);
    BoardAnalysis a = analyzeBoard(merged);
    if (column >= static_cast<int>(a.vertical.size()) || !a.vertical[column])
      return;
    const auto& v = *a.vertical[column];
    if (v.type != st.type || v.rootPc != st.rootPc) return;

    BoardAnalysis committed = analyzeBoard(game_->boardColumns());
    if (column >= static_cast<int>(committed.vertical.size()) ||
        !committed.vertical[column] ||
        committed.vertical[column]->type != st.type ||
        committed.vertical[column]->rootPc != st.rootPc) {
      tutorialChordReady_ = true;
      tipDirty_ = true;
      return;
    }

    std::vector<int> midis;
    for (const auto& n : merged[column]) midis.push_back(n.midi);
    audio_.play(AudioEngine::synthesizeStack(midis, 0.8));
    pushLog("DONE: " + pretty(patternDisplayName(st.type, st.rootPc)) +
            " - the " + degreeJob(st.rootPc) + " blend. Hear that glow?");
    ++tutorialStep_;
    tutorialChordReady_ = false;
    hintLevel_ = 0;
    tipDirty_ = true;
  }

  // --- little audio feedback helpers ---------------------------------------

  void playNoteSound(int midi) {
    audio_.play(AudioEngine::synthesizeStack({midi}, 0.35));
  }

  // Plays everything currently sounding on a beat (committed + staged).
  void playColumnSound(int column) {
    if (column < 0 || column >= static_cast<int>(lastMerged_.size()) ||
        lastMerged_[column].empty())
      return;
    std::vector<int> midis;
    for (const auto& n : lastMerged_[column]) midis.push_back(n.midi);
    audio_.play(AudioEngine::synthesizeStack(midis, 0.6));
  }

  void announceBoss() {
    if (game_->blind.bossRule == BossRuleType::None) return;
    const auto& def = bossRuleDefinition(game_->blind.bossRule);
    std::string line = std::string("BOSS RULE ") + def.name + ": " +
                       def.description;
    if (game_->blind.bossRule == BossRuleType::TheMute)
      line += " (" + colorName(game_->blind.mutedPc) + " is voided)";
    pushLog(line);
    pushLog(bossPlanText());
  }

  void pushLog(const std::string& line) {
    log_.push_back(line);
    while (log_.size() > 80) log_.pop_front();
  }

  bool tooSmall() {
    if (COLS >= kMinCols && LINES >= kMinRows) return false;
    erase();
    std::string msg = "Please resize the terminal to at least 100x30.";
    char cur[64];
    std::snprintf(cur, sizeof(cur), "Current size: %dx%d", COLS, LINES);
    mvaddstr(std::max(0, LINES / 2 - 1),
             std::max(0, (COLS - static_cast<int>(msg.size())) / 2),
             msg.c_str());
    mvaddstr(std::max(0, LINES / 2 + 1),
             std::max(0, (COLS - static_cast<int>(std::string(cur).size())) / 2),
             cur);
    wnoutrefresh(stdscr);
    doupdate();
    return true;
  }

  void drawHeaderBar(const std::string& text) {
    attron(pairAttr(kPairHeader, A_REVERSE));
    mvaddstr(0, 0, fit(" " + text, COLS).c_str());
    attroff(pairAttr(kPairHeader, A_REVERSE));
  }

  // Draws a row of clickable [ label ] buttons; records their hit rects.
  void drawButtons(int y,
                   const std::vector<std::pair<std::string, int>>& defs,
                   std::vector<ButtonHit>* out, bool centered,
                   const std::string& trailing = "") {
    if (out) out->clear();
    int total = 0;
    for (const auto& d : defs) total += static_cast<int>(d.first.size()) + 4 + 2;
    total -= 2;
    int x = centered ? std::max(1, (COLS - total) / 2) : 2;
    mvaddstr(y, 0, fit("", COLS).c_str());
    for (const auto& d : defs) {
      std::string label = "[ " + d.first + " ]";
      attron(pairAttr(kPairHeader, A_REVERSE));
      mvaddstr(y, x, label.c_str());
      attroff(pairAttr(kPairHeader, A_REVERSE));
      if (out)
        out->push_back({{x, y, static_cast<int>(label.size()), 1}, d.second});
      x += static_cast<int>(label.size()) + 2;
    }
    if (!trailing.empty() && x + 2 < COLS) {
      attron(pairAttr(kPairDisabled, A_DIM));
      mvaddstr(y, x + 1, fit(trailing, COLS - x - 2).c_str());
      attroff(pairAttr(kPairDisabled, A_DIM));
    }
  }

  // Shared mouse translation for simple screens: clicking a button returns
  // its key; clicking an item selects it and returns itemKey (0 = select
  // only); motion hovers the selection.
  int mouseToKey(const MEVENT& ev, const std::vector<ButtonHit>& buttons,
                 const std::vector<Rect>& items = {}, int* selected = nullptr,
                 int itemKey = 0) {
    bool act = ev.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED);
    for (const auto& b : buttons)
      if (b.r.contains(ev.x, ev.y)) return act ? b.key : 0;
    for (size_t i = 0; i < items.size(); ++i) {
      if (items[i].contains(ev.x, ev.y)) {
        if (selected) *selected = static_cast<int>(i);
        return act ? itemKey : 0;
      }
    }
    return 0;
  }

  // Waits for a key on simple screens; resolves mouse events through the
  // given hit regions.
  int waitKey(const std::vector<ButtonHit>& buttons = {},
              const std::vector<Rect>& items = {}, int* selected = nullptr,
              int itemKey = 0) {
    while (true) {
      int ch = readKey();
      if (ch == KEY_RESIZE) return ch;
      if (ch == KEY_MOUSE) {
        MEVENT ev;
        if (getmouse(&ev) != OK) continue;
        int key = mouseToKey(ev, buttons, items, selected, itemKey);
        if (key) return key;
        return KEY_RESIZE;  // redraw (hover may have moved the selection)
      }
      if (ch == 'm' || ch == 'M') {
        audio_.toggleMute();
        return KEY_RESIZE;
      }
      return ch;
    }
  }

  std::string headerText() {
    const auto& run = game_->run;
    const auto& blind = game_->blind;
    char buf[200];
    std::snprintf(buf, sizeof(buf),
                  "◆ %s │ ANTE %d/%d │ %s │ TARGET %lld │ $%d%s%s",
                  kGameTitle, run.ante, kAnteCount, blindName(blind.type),
                  blind.target, run.money, audio_.muted() ? " │ MUTED" : "",
                  audioFailed_ ? " (no audio device)" : "");
    return buf;
  }

  bool confirm(const std::string& question) {
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        int width = std::max(24, static_cast<int>(question.size()) + 6);
        int x = std::max(0, (COLS - width) / 2);
        int y = LINES / 2 - 2;
        attron(pairAttr(kPairSelected, A_REVERSE));
        for (int r = 0; r < 5; ++r) mvaddstr(y + r, x, fit(" ", width).c_str());
        mvaddstr(y + 1, x, fit("   " + question, width).c_str());
        attroff(pairAttr(kPairSelected, A_REVERSE));
        buttons.clear();
        std::string yes = "[ Yes (Y) ]", no = "[ No (N) ]";
        int bx = x + 3;
        attron(A_REVERSE);
        mvaddstr(y + 3, bx, yes.c_str());
        mvaddstr(y + 3, bx + static_cast<int>(yes.size()) + 3, no.c_str());
        attroff(A_REVERSE);
        buttons.push_back({{bx, y + 3, static_cast<int>(yes.size()), 1}, 'y'});
        buttons.push_back({{bx + static_cast<int>(yes.size()) + 3, y + 3,
                            static_cast<int>(no.size()), 1},
                           'n'});
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = readKey();
      if (ch == KEY_MOUSE) {
        MEVENT ev;
        if (getmouse(&ev) == OK) ch = mouseToKey(ev, buttons);
      }
      if (ch == 'y' || ch == 'Y') return true;
      if (ch == 'n' || ch == 'N' || ch == 27) return false;
    }
  }

  // --- Main menu / help ----------------------------------------------------

  // ==========================================================================
  // LESSONS: a guided man page. Each page teaches ONE idea about music, with
  // a tiny sandbox that uses the real recognition engine. No score pressure,
  // no timers - read, try, hear, next.
  // ==========================================================================

  struct Lesson {
    const char* name;                        // NAME section
    std::vector<const char*> description;    // DESCRIPTION lines
    std::vector<const char*> tryIt;          // TRY IT lines
    int boardCols;                           // 0 = no board on this page
    std::vector<int> hand;                   // midis offered
    std::vector<std::vector<int>> preBoard;  // preplaced midis per beat
    int task;                                // Task id below
  };
  enum LessonTask {
    kTaskPlaceDeepest = 0,  // hear, compare, choose: sizes are depth
    kTaskBuildMirror,       // one color, three sizes -> MIRROR
    kTaskFifth,             // wheel ORDER: neighbors always agree
    kTaskStackTwo,          // discovery: a clear mix AND a curdle
    kTaskMajorChord,
    kTaskMinorChord,
    kTaskPlaceTwoAndHear,   // rhythm: fire-gap-fire-gap
    kTaskMakeRun,
    kTaskWideChord,
    kTaskClashFix,
    kTaskArrangement,
    kTaskPerform,
    kTaskScore20,           // capstone: any route to 20 points
    kTaskRead,
  };

  static const std::vector<Lesson>& lessonPages() {
    // Stealth curriculum: every page is a little toy. The player learns real
    // harmony as color logic - wheel neighbors, trio shapes, near-opposite
    // curdles - and is never once told it is music. The hum is "feedback".
    static const std::vector<Lesson> pages = {
        {"which hum is deepest?",
         {"Three crystals. Each one hums when you poke it - deeper or "
          "keener.",
          "A crystal is a COLOR plus a SIZE, and size IS depth: bigger "
          "crystals hum lower.",
          "(Remember these three. They have plans together.)"},
         {"PUZZLE: poke all three, then socket the DEEPEST one."},
         1,
         {60, 64, 67},
         {},
         kTaskPlaceDeepest},
        {"the same-color club",
         {"These three crystals are all RED - one color, three sizes.",
          "Poke them: the same voice, deeper or keener. Two sizes of one "
          "color always agree.",
          "Stack sizes of ONE color and they snap into something with a "
          "name."},
         {"PUZZLE: stack all three Reds in the socket. What do they "
          "make?"},
         1,
         {48, 60, 72},
         {},
         kTaskBuildMirror},
        {"the wheel is a rainbow",
         {"The twelve Colors sit on a WHEEL - and you already know the "
          "order:",
          "Red Orange Yellow Green Blue Indigo Violet ... with in-between "
          "shades",
          "(Rust, Amber, Teal, Azure, Plum) tucked between some of them.",
          "Colors spaced APART on the wheel lock together and RING."},
         {"PUZZLE: two of these three ring as one from across the wheel - "
          "find the",
          "pair. (The close pair only blurs.)"},
         1,
         {60, 62, 67},
         {},
         kTaskFifth},
        {"mix or fight",
         {"Two crystals in the SAME socket fire together, and their colors "
          "MIX: watch",
          "the strip under the socket. Some pairs blend into one clear "
          "hue. One pair",
          "in this tray curdles murky and grey. Your ear already knows "
          "which is which."},
         {"PUZZLE: find a pair that mixes CLEAR. Take it back (U) and "
          "find the pair",
          "that CURDLES. You need to hear both to move on."},
         1,
         {60, 61, 64, 67},
         {},
         kTaskStackTwo},
        {"the bright trio",
         {"Three matched colors at once snap into ONE bigger glow - solid, "
          "bright,",
          "finished. That set is a BRIGHT TRIO - and this one is Red "
          "Yellow Blue,",
          "the three primaries. Red and Yellow already wait below."},
         {"PUZZLE: add the missing color. The wrong ones will feel off - "
          "trust your ear."},
         1,
         {65, 67, 69},
         {{60, 64}},
         kTaskMajorChord},
        {"the dusk turn",
         {"Take the Bright Trio and swap its accent: Yellow out, Amber "
          "in - one",
          "in-between shade lower. Same shape, but the mood flips: softer, "
          "cloudier.",
          "Bright sets get called BRIGHT, moody ones DUSK. Or keep saying "
          "happy and sad. Everyone secretly does."},
         {"PUZZLE: build the moody version: Red, Amber, and Blue.",
          "U takes back a mistake."},
         1,
         {60, 63, 64, 67},
         {},
         kTaskMinorChord},
        {"the firing line",
         {"The Rack fires left to right: a crystal fires, an empty socket "
          "is a gap of",
          "silence. Fire, gap, fire, gap... that pulse is the machine's "
          "stride.",
          "Gaps are not wasted sockets. They are part of the pattern."},
         {"PUZZLE: make the pattern FIRE-GAP-FIRE-GAP: crystals in sockets "
          "1 and 3,",
          "nothing in 2 and 4. Then press V and feel the stride."},
         4,
         {60, 62, 64, 67},
         {},
         kTaskPlaceTwoAndHear},
        {"the stairway",
         {"Instead of stacking crystals, let them WALK - one per socket, "
          "each a small",
          "step keener than the last. Now it is not a glow; it is a line "
          "going",
          "somewhere. That is a STAIRWAY."},
         {"PUZZLE: place three crystals in sockets 1, 2, 3, each one a "
          "step higher.",
          "Press V and watch it climb."},
         4,
         {60, 62, 64, 65},
         {},
         kTaskMakeRun},
        {"go wide",
         {"The same three colors get richer when you spread the SIZES - "
          "one big,",
          "one middle, one small. Big room, same furniture.",
          "The bench pays extra for it too - watch the points under the "
          "socket."},
         {"PUZZLE: build the Bright Trio again, but WIDE: Big Red, Mid "
          "Yellow, Small Blue.",
          "Exactly those three - nothing spare."},
         1,
         {48, 52, 64, 67, 79},
         {},
         kTaskWideChord},
        {"the smear",
         {"Rust sits TOUCHING Red on the wheel - the shade in between. "
          "Too close.",
          "Force them into one socket and they crowd each other: a sour, "
          "curdled smear.",
          "When it sounds wrong, it is wrong: the bench subtracts points "
          "for it.",
          "Your ear was the judge all along. The score just agrees."},
         {"PUZZLE: drop the spare Rust onto the trio. Hear the smear, "
          "watch the -5.",
          "Then press U to make peace."},
         1,
         {61},
         {{60, 64, 67}},
         kTaskClashFix},
        {"blend + line = craft",
         {"A Blend is the ground. A line is someone walking on it. Put "
          "BOTH on the",
          "Rack and it stops being an exercise - it is a finished little "
          "piece.",
          "The bench notices, and pays a bonus when you do both at once."},
         {"PUZZLE: socket 1 already has ground. Walk your three crystals "
          "up sockets",
          "2, 3, 4."},
         4,
         {62, 64, 65},
         {{48, 60, 64, 67}},
         kTaskArrangement},
        {"the receipt",
         {"When you are done building, the machine fires your Rack once "
          "and you get",
          "paid: every glow you made, itemized.",
          "This Rack holds a wide blend, a walking line, and their craft "
          "bonus."},
         {"PUZZLE: guess what it pays. Then press Enter and check the "
          "receipt."},
         4,
         {},
         {{48, 60, 64, 67}, {62}, {64}, {65}},
         kTaskPerform},
        {"prove it",
         {"Everything you know, one socket: sizes are depth, spaced "
          "partners ring,",
          "trios snap, quads outrank them, wide pays extra.",
          "There is more than one road to 20. Between rounds, a shop "
          "sells Modules",
          "and Charms that bend these rules - your style will pick its "
          "favorites."},
         {"PUZZLE: score at least 20 points in the one socket. Any way "
          "you like.",
          "When the bar fills - go play the real thing."},
         1,
         {48, 50, 52, 55, 58, 64, 67, 70},
         {},
         kTaskScore20},
    };
    return pages;
  }

  bool screenLessons() {
    const auto& pages = lessonPages();
    int page = 0;
    // Sandbox state, rebuilt on every page change.
    std::vector<std::vector<int>> board;
    std::vector<int> hand;
    std::vector<std::pair<int, int>> undo;  // (midi, column)
    std::set<int> heard;
    int selectedCard = 0;
    bool previewed = false, performed = false, complete = false, dinged = false;
    bool sawClash = false, sawSweet = false;
    bool showWhy = false;
    Rect whatRect{};
    std::vector<std::string> whatWhy;
    std::vector<std::string> output;  // lesson 8 receipt
    std::vector<Rect> cardRects, beatRects;
    std::vector<ButtonHit> buttons;

    auto loadPage = [&]() {
      const Lesson& L = pages[page];
      board.assign(std::max(0, L.boardCols), {});
      for (size_t i = 0; i < L.preBoard.size() && i < board.size(); ++i)
        board[i] = L.preBoard[i];
      hand = L.hand;
      undo.clear();
      heard.clear();
      output.clear();
      selectedCard = 0;
      previewed = performed = dinged = false;
      sawClash = false;
      sawSweet = false;
      showWhy = false;
      whatRect = Rect{};
      whatWhy.clear();
      complete = L.task == kTaskRead;
    };

    auto columnsOf = [&]() {
      BoardColumns cols(board.size());
      for (size_t t = 0; t < board.size(); ++t)
        for (int midi : board[t]) {
          BoardNote n;
          n.cardId = midi;
          n.midi = midi;
          n.pitchClass = ((midi % 12) + 12) % 12;
          cols[t].push_back(n);
        }
      return cols;
    };

    auto columnPcs = [&](size_t t) {
      std::set<int> pcs;
      for (int midi : board[t]) pcs.insert(((midi % 12) + 12) % 12);
      return pcs;
    };

    auto checkComplete = [&]() {
      const Lesson& L = pages[page];
      bool was = complete;
      switch (L.task) {
        case kTaskPlaceDeepest: {
          // The deepest crystal, ALONE: a pile is not an answer.
          int placedTotal = 0;
          bool deepestAlone = false;
          for (const auto& c : board) {
            placedTotal += static_cast<int>(c.size());
            if (c.size() == 1 && c[0] == 60) deepestAlone = true;
          }
          complete = deepestAlone && placedTotal == 1;
          break;
        }
        case kTaskBuildMirror: {
          auto a = analyzeBoard(columnsOf());
          complete = false;
          for (const auto& v : a.vertical)
            if (v && v->type == PatternType::Octave) complete = true;
          break;
        }
        case kTaskFifth: {
          auto a = analyzeBoard(columnsOf());
          complete = false;
          for (const auto& v : a.vertical)
            if (v && v->type == PatternType::PerfectFifth) complete = true;
          break;
        }
        case kTaskPlaceTwoAndHear: {
          // Fire-gap-fire-gap: the gaps are part of the answer.
          complete = board.size() >= 4 && !board[0].empty() &&
                     board[1].empty() && !board[2].empty() &&
                     board[3].empty() && previewed;
          break;
        }
        case kTaskStackTwo: {
          // The real lesson is the CONTRAST, heard deliberately: only a
          // socket holding EXACTLY TWO crystals counts as trying a pair.
          // Dumping the whole tray in teaches nothing and counts nothing.
          for (size_t t = 0; t < board.size(); ++t) {
            auto pcs = columnPcs(t);
            if (board[t].size() != 2 || pcs.size() != 2) continue;
            int a = *pcs.begin(), b = *std::next(pcs.begin());
            int d = std::abs(a - b);
            d = std::min(d, 12 - d);
            if (d == 1) sawClash = true;
            else sawSweet = true;
          }
          complete = sawSweet && sawClash;
          break;
        }
        case kTaskMajorChord: {
          // A CLEAN trio: every crystal in the socket must belong to it.
          auto a = analyzeBoard(columnsOf());
          complete = false;
          for (size_t t = 0; t < board.size(); ++t)
            if (a.vertical[t] &&
                a.vertical[t]->type == PatternType::MajorTriad &&
                a.vertical[t]->rootPc == 0 &&
                a.vertical[t]->scoringIdx.size() == board[t].size())
              complete = true;
          break;
        }
        case kTaskMinorChord: {
          auto a = analyzeBoard(columnsOf());
          complete = false;
          for (size_t t = 0; t < board.size(); ++t)
            if (a.vertical[t] &&
                a.vertical[t]->type == PatternType::MinorTriad &&
                a.vertical[t]->rootPc == 0 &&
                a.vertical[t]->scoringIdx.size() == board[t].size())
              complete = true;
          break;
        }
        case kTaskMakeRun:
          complete = !analyzeBoard(columnsOf()).horizontal.empty();
          break;
        case kTaskWideChord: {
          // EXACTLY three crystals, one per color, spread wide: choosing
          // which three is the puzzle - dumping all five is not.
          complete = false;
          for (size_t t = 0; t < board.size(); ++t) {
            if (board[t].size() != 3) continue;
            auto pcs = columnPcs(t);
            if (!(pcs.count(0) && pcs.count(4) && pcs.count(7))) continue;
            int lo = 1 << 20, hi = -1;
            for (int m : board[t]) { lo = std::min(lo, m); hi = std::max(hi, m); }
            if (hi - lo >= 24) complete = true;
          }
          break;
        }
        case kTaskClashFix: {
          auto cols = columnsOf();
          auto analysis = analyzeBoard(cols);
          bool anyClash = false;
          for (size_t t = 0; t < cols.size(); ++t) {
            std::vector<int> sIdx;
            if (analysis.vertical[t]) sIdx = analysis.vertical[t]->scoringIdx;
            for (bool f : clashFlags(cols[t], sIdx)) anyClash = anyClash || f;
          }
          if (anyClash) sawClash = true;
          complete = sawClash && !anyClash;
          break;
        }
        case kTaskArrangement: {
          auto analysis = analyzeBoard(columnsOf());
          bool chord = false;
          for (const auto& v : analysis.vertical)
            if (v && isChordPattern(v->type)) chord = true;
          complete = chord && !analysis.horizontal.empty();
          break;
        }
        case kTaskPerform:
          complete = performed;
          break;
        case kTaskScore20: {
          auto cols = columnsOf();
          BoardScoreContext sctx;
          sctx.columns = cols;
          sctx.analysis = analyzeBoard(cols);
          sctx.config = BoardConfig{};
          sctx.patternLevels.assign(kPatternTypeCount, 1);
          complete = scoreBoard(sctx).total >= 20;
          break;
        }
        default:
          complete = true;
          break;
      }
      if (complete && !was && !dinged) {
        dinged = true;
        // Each completion is a tiny reveal you HEAR - not a ding, the idea
        // itself, queued so it never cuts off the note being heard.
        switch (L.task) {
          case kTaskPlaceDeepest:  // down, down: depth has a direction
            audio_.queue(AudioEngine::synthesizeMelody({60, 48, 36}, 0.16));
            break;
          case kTaskBuildMirror:  // one color, three sizes: one voice
            audio_.queue(AudioEngine::synthesizeMelody({48, 60, 72}, 0.12));
            audio_.queue(AudioEngine::synthesizeStack({48, 60, 72}, 0.8));
            break;
          case kTaskFifth:  // neighbors agree, then agree bigger
            audio_.queue(AudioEngine::synthesizeStack({60, 67}, 0.5));
            audio_.queue(AudioEngine::synthesizeStack({48, 55, 60, 67}, 0.9));
            break;
          case kTaskScore20: {  // the capstone: your solve, then applause
            std::vector<std::vector<int>> midis(board.begin(), board.end());
            audio_.queue(AudioEngine::synthesizeBoard(midis, 90));
            audio_.queue(AudioEngine::synthesizeMelody({72, 76, 79, 84}, 0.1));
            break;
          }
          case kTaskMinorChord:  // the mood flip, back to back
            audio_.queue(AudioEngine::synthesizeStack({60, 64, 67}, 0.55));
            audio_.queue(AudioEngine::synthesizeStack({60, 63, 67}, 0.9));
            break;
          case kTaskWideChord:  // same recipe, bigger room
            audio_.queue(AudioEngine::synthesizeStack({60, 64, 67}, 0.55));
            audio_.queue(AudioEngine::synthesizeStack({48, 64, 79}, 0.9));
            break;
          case kTaskMakeRun:  // the stairway keeps climbing on its own
            audio_.queue(AudioEngine::synthesizeMelody(
                {60, 62, 64, 65, 67, 69, 71, 72}, 0.11));
            break;
          case kTaskClashFix:  // peace restored
            audio_.queue(AudioEngine::synthesizeStack({60, 64, 67}, 0.8));
            break;
          case kTaskArrangement: {  // the little piece plays itself
            std::vector<std::vector<int>> midis(board.begin(), board.end());
            audio_.queue(AudioEngine::synthesizeBoard(midis, 90));
            break;
          }
          default:
            audio_.queue(AudioEngine::synthesizeMelody({76, 84}, 0.09));
            break;
        }
      }
    };

    auto hearBoard = [&]() {
      std::vector<std::vector<int>> midis(board.begin(), board.end());
      bool any = false;
      for (const auto& c : midis) any = any || !c.empty();
      if (any) {
        audio_.play(AudioEngine::synthesizeBoard(midis, 90));
        previewed = true;
      }
    };

    auto placeSelected = [&](int column) {
      if (hand.empty() || column < 0 ||
          column >= static_cast<int>(board.size()))
        return;
      selectedCard = clampInt(selectedCard, 0,
                              static_cast<int>(hand.size()) - 1);
      int midi = hand[selectedCard];
      board[column].push_back(midi);
      undo.push_back({midi, column});
      hand.erase(hand.begin() + selectedCard);
      selectedCard = clampInt(selectedCard, 0,
                              std::max(0, static_cast<int>(hand.size()) - 1));
      // Hear what you just made: the whole beat.
      audio_.play(AudioEngine::synthesizeStack(
          std::vector<int>(board[column].begin(), board[column].end()), 0.7));
    };

    loadPage();
    while (true) {
      if (!tooSmall()) {
        erase();
        const Lesson& L = pages[page];
        bool anySpare = false;
        // man-style header.
        std::string pageMark = "CHROMA(1)";
        std::string mid = "Lesson " + std::to_string(page + 1) + " of " +
                          std::to_string(pages.size());
        attron(A_BOLD);
        mvaddstr(0, 2, pageMark.c_str());
        mvaddstr(0, (COLS - static_cast<int>(mid.size())) / 2, mid.c_str());
        mvaddstr(0, COLS - static_cast<int>(pageMark.size()) - 2,
                 pageMark.c_str());
        attroff(A_BOLD);
        drawRainbowRule(1, 2, COLS - 4);
        drawRainbowRule(LINES - 2, 2, COLS - 4);

        int row = 2;
        attron(A_BOLD);
        mvaddstr(row++, 2, "NAME");
        attroff(A_BOLD);
        mvaddstr(row++, 7, pretty(L.name).c_str());
        ++row;
        attron(A_BOLD);
        mvaddstr(row++, 2, "DESCRIPTION");
        attroff(A_BOLD);
        for (const char* line : L.description)
          mvaddstr(row++, 7, fit(pretty(line), COLS - 9).c_str());
        ++row;
        attron(A_BOLD);
        mvaddstr(row++, 2, L.task == kTaskRead ? "SEE ALSO" : "TRY IT");
        attroff(A_BOLD);
        for (const char* line : L.tryIt)
          mvaddstr(row++, 7, fit(pretty(line), COLS - 9).c_str());
        ++row;

        // Sandbox: mini board.
        beatRects.clear();
        if (!board.empty()) {
          const int cellW = 12;
          const int boardW =
              static_cast<int>(board.size()) * (cellW + 1) + 1;
          const int x0 = std::max(3, (COLS - boardW) / 2 + 1);
          int tallest = 2;
          for (const auto& c : board)
            tallest = std::max(tallest, static_cast<int>(c.size()));
          for (size_t t = 0; t < board.size(); ++t) {
            std::string label = std::to_string(t + 1);
            mvaddstr(row, x0 + static_cast<int>(t) * (cellW + 1) + cellW / 2,
                     label.c_str());
          }
          auto rule = [&](int y, const char* l, const char* m,
                          const char* r) {
            std::string line = l;
            for (size_t t = 0; t < board.size(); ++t) {
              for (int i = 0; i < cellW; ++i) line += "─";
              line += (t + 1 < board.size()) ? m : r;
            }
            mvaddstr(y, x0 - 1, line.c_str());
          };
          rule(row + 1, "┌", "┬", "┐");
          for (int r2 = 0; r2 < tallest; ++r2) {
            int y = row + 2 + r2;
            mvaddstr(y, x0 - 1, "│");
            for (size_t t = 0; t < board.size(); ++t) {
              int x = x0 + static_cast<int>(t) * (cellW + 1);
              int idxFromBottom = tallest - 1 - r2;
              std::string cell;
              int cellAttr = 0;
              if (idxFromBottom < static_cast<int>(board[t].size())) {
                std::vector<int> sorted(board[t]);
                std::sort(sorted.begin(), sorted.end());
                cell = crystalShort(sorted[idxFromBottom]);
                cellAttr = colorAttrForMidi(sorted[idxFromBottom]) | A_BOLD;
              }
              int cw = static_cast<int>(displayWidth(cell));
              int padc = (cellW - cw) / 2;
              std::string padded =
                  std::string(std::max(0, padc), ' ') + cell +
                  std::string(std::max(0, cellW - padc - cw), ' ');
              if (cellAttr) attron(cellAttr);
              mvaddstr(y, x, padded.c_str());
              if (cellAttr) attroff(cellAttr);
              mvaddstr(y, x + cellW, "│");
            }
          }
          rule(row + 2 + tallest, "└", "┴", "┘");
          // Glow strip with live hand labels: the sandbox judges exactly
          // like the real Rack does.
          auto glowAnalysis = analyzeBoard(columnsOf());
          for (size_t t = 0; t < board.size(); ++t) {
            if (board[t].empty()) continue;
            std::vector<int> pcs;
            std::set<int> uniq;
            for (int midi : board[t]) {
              pcs.push_back(((midi % 12) + 12) % 12);
              uniq.insert(((midi % 12) + 12) % 12);
            }
            std::string label;
            if (t < glowAnalysis.vertical.size() &&
                glowAnalysis.vertical[t]) {
              const auto& v = *glowAnalysis.vertical[t];
              label = rankLabel(v.type) + " " +
                      std::to_string(patternDefinition(v.type).basePoints);
              const int dead = static_cast<int>(board[t].size()) -
                               static_cast<int>(v.scoringIdx.size());
              if (dead > 0) label += " ✕" + std::to_string(dead);
              anySpare = anySpare || dead > 0;
            } else {
              for (const auto& h : glowAnalysis.horizontal)
                if (h.startColumn <= static_cast<int>(t) &&
                    static_cast<int>(t) <= h.endColumn) {
                  label = rankLabel(h.type);
                  break;
                }
            }
            int gx = x0 + static_cast<int>(t) * (cellW + 1);
            int attr = glowAttrFor(pcs);
            attron(attr);
            mvaddstr(row + 3 + tallest, gx,
                     glowBar(cellW, static_cast<int>(uniq.size()), label)
                         .c_str());
            attroff(attr);
          }
          for (size_t t = 0; t < board.size(); ++t)
            beatRects.push_back({x0 + static_cast<int>(t) * (cellW + 1), row,
                                 cellW, tallest + 4});
          // Live recognition feedback right under the sandbox.
          std::string what;
          auto analysis = analyzeBoard(columnsOf());
          for (size_t t = 0; t < analysis.vertical.size(); ++t)
            if (analysis.vertical[t])
              what += std::to_string(t + 1) + ":" +
                      patternDisplayName(analysis.vertical[t]->type,
                                         analysis.vertical[t]->rootPc) +
                      "  ";
          for (const auto& h : analysis.horizontal)
            what += patternDisplayName(h.type, h.rootPc) + " " +
                    std::to_string(h.startColumn + 1) + "-" +
                    std::to_string(h.endColumn + 1) + "  ";
          if (!what.empty()) {
            BoardScoreContext lctx;
            lctx.columns = columnsOf();
            lctx.analysis = analysis;
            lctx.config = BoardConfig{};
            lctx.patternLevels.assign(kPatternTypeCount, 1);
            ScoreBreakdown lbd = scoreBoard(lctx);
            what += "·  " + std::to_string(lbd.points) + " pts × " +
                    std::to_string(lbd.mult) + " = " +
                    std::to_string(lbd.total);
          }
          whatWhy.clear();
          whatRect = Rect{};
          for (const auto& v : analysis.vertical)
            if (v) whatWhy.push_back(patternExplanation(v->type));
          for (const auto& h : analysis.horizontal)
            whatWhy.push_back(patternExplanation(h.type));
          if (!what.empty()) {
            int wx = std::max(
                2, (COLS - static_cast<int>(displayWidth(pretty(what)))) / 2);
            whatRect = {wx, row + 4 + tallest,
                        static_cast<int>(displayWidth(pretty(what))), 1};
            attron(pairAttr(kPairScoring, A_BOLD));
            mvaddstr(row + 4 + tallest, wx, pretty(what).c_str());
            attroff(pairAttr(kPairScoring, A_BOLD));
          }
          row += 6 + tallest;
        }

        // Sandbox: mini hand.
        cardRects.clear();
        if (!hand.empty()) {
          const int cardW = 10;
          int x = std::max(2, (COLS - static_cast<int>(hand.size()) * cardW) / 2);
          for (size_t i = 0; i < hand.size(); ++i) {
            bool sel = static_cast<int>(i) == selectedCard;
            int attr = sel ? pairAttr(kPairSelected, A_REVERSE)
                           : colorAttrForMidi(hand[i]) | A_BOLD;
            attron(attr);
            mvaddstr(row, x,
                     fit("[" + crystalShort(hand[i]) + "]", cardW - 1)
                         .c_str());
            attroff(attr);
            cardRects.push_back({x, row, cardW - 1, 1});
            x += cardW;
          }
          row += 2;
        }

        // Lesson 8 receipt.
        if (!output.empty()) {
          attron(A_BOLD);
          mvaddstr(row++, 2, "OUTPUT");
          attroff(A_BOLD);
          for (const auto& line : output)
            mvaddstr(row++, 7, fit(pretty(line), COLS - 9).c_str());
          ++row;
        }

        // Status.
        if (complete) {
          attron(pairAttr(kPairScoring, A_BOLD));
          std::string done = page + 1 < static_cast<int>(pages.size())
                                 ? "✔ got it - press N (or Enter) for the "
                                   "next lesson"
                                 : "✔ lessons complete - press N to return "
                                   "to the menu";
          mvaddstr(row++, 7, done.c_str());
          attroff(pairAttr(kPairScoring, A_BOLD));
        } else if (anySpare) {
          attron(pairAttr(kPairWarning, A_BOLD));
          mvaddstr(row++, 7,
                   "✕ spare crystals score nothing - the puzzle wants a "
                   "clean set (U takes them back)");
          attroff(pairAttr(kPairWarning, A_BOLD));
        } else {
          attron(pairAttr(kPairDisabled, A_DIM));
          mvaddstr(row++, 7, "... try it above (S skips)");
          attroff(pairAttr(kPairDisabled, A_DIM));
        }

        drawButtons(LINES - 1,
                    {{"Back (B)", 'b'},
                     {"Hear (V)", 'v'},
                     {"Undo (U)", 'u'},
                     {"Skip (S)", 's'},
                     {"Next (N)", 'n'},
                     {"Quit lessons (Q)", 'q'}},
                    &buttons, true);
        // Hovering the recognition line explains every name it shows.
        if (showWhy && !whatWhy.empty()) {
          std::vector<std::string> plines;
          for (const auto& l : whatWhy)
            for (auto& w2 : wrapText(pretty(l), 66)) plines.push_back(w2);
          int w = 20;
          for (const auto& l : plines)
            w = std::max(w, static_cast<int>(displayWidth(l)));
          w += 4;
          int ph = static_cast<int>(plines.size()) + 2;
          int px = (COLS - w) / 2;
          int py = std::max(2, LINES - 3 - ph);
          attron(pairAttr(kPairSelected, A_REVERSE));
          for (int i = 0; i < ph; ++i)
            mvaddstr(py + i, px, fit(" ", w).c_str());
          mvaddstr(py, px, fit(" WHY THESE NAMES", w).c_str());
          for (size_t i = 0; i < plines.size(); ++i)
            mvaddstr(py + 1 + static_cast<int>(i), px,
                     fit("  " + plines[i], w).c_str());
          attroff(pairAttr(kPairSelected, A_REVERSE));
        }
        wnoutrefresh(stdscr);
        doupdate();
      }

      int ch = readKey();
      if (ch == KEY_MOUSE) {
        MEVENT ev;
        if (getmouse(&ev) != OK) continue;
        if (!(ev.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED))) {
          showWhy = whatRect.contains(ev.x, ev.y) && !whatWhy.empty();
          continue;
        }
        ch = 0;
        for (const auto& b : buttons)
          if (b.r.contains(ev.x, ev.y)) ch = b.key;
        if (!ch) {
          for (size_t i = 0; i < cardRects.size(); ++i) {
            if (cardRects[i].contains(ev.x, ev.y)) {
              selectedCard = static_cast<int>(i);
              heard.insert(hand[i]);
              playNoteSound(hand[i]);
              checkComplete();
            }
          }
          for (size_t t = 0; t < beatRects.size(); ++t) {
            if (beatRects[t].contains(ev.x, ev.y)) {
              placeSelected(static_cast<int>(t));
              checkComplete();
            }
          }
          continue;
        }
      }
      const Lesson& L = pages[page];
      switch (ch) {
        case KEY_LEFT:
          if (selectedCard > 0) --selectedCard;
          break;
        case KEY_RIGHT:
          if (selectedCard + 1 < static_cast<int>(hand.size()))
            ++selectedCard;
          break;
        case ' ':
          if (!hand.empty()) {
            heard.insert(hand[selectedCard]);
            playNoteSound(hand[selectedCard]);
            checkComplete();
          }
          break;
        case '1': case '2': case '3': case '4':
          placeSelected(ch - '1');
          checkComplete();
          break;
        case 'v': case 'V':
          hearBoard();
          checkComplete();
          break;
        case 'u': case 'U':
          if (!undo.empty()) {
            auto [midi, column] = undo.back();
            undo.pop_back();
            auto& col = board[column];
            for (auto it = col.rbegin(); it != col.rend(); ++it)
              if (*it == midi) { col.erase(std::next(it).base()); break; }
            hand.push_back(midi);
            checkComplete();
          }
          break;
        case '\n': case '\r': case KEY_ENTER:
          if (L.task == kTaskPerform && !performed) {
            performed = true;
            auto cols = columnsOf();
            std::vector<std::vector<int>> midis(board.begin(), board.end());
            audio_.play(AudioEngine::synthesizeBoard(midis, 90));
            BoardScoreContext ctx;
            ctx.columns = cols;
            ctx.analysis = analyzeBoard(cols);
            ctx.config = BoardConfig{};
            ctx.patternLevels.assign(kPatternTypeCount, 1);
            ScoreBreakdown bd = scoreBoard(ctx);
            for (const auto& ev2 : bd.events)
              if (output.size() < 6) output.push_back(ev2.label);
            checkComplete();
            break;
          }
          [[fallthrough]];
        case 'n': case 'N':
          if (complete || L.task == kTaskRead) {
            if (page + 1 >= static_cast<int>(pages.size())) return true;
            ++page;
            loadPage();
          }
          break;
        case 's': case 'S':
          if (page + 1 >= static_cast<int>(pages.size())) return true;
          ++page;
          loadPage();
          break;
        case 'b': case 'B':
          if (page > 0) { --page; loadPage(); }
          break;
        case 'q': case 'Q': case 27:
          return false;
        default:
          break;
      }
    }
  }

  int screenMainMenu() {
    int selected = 0;
    const char* items[4] = {"TUTORIAL: FROM ZERO", "START RUN", "GALLERY",
                            "QUIT"};
    std::vector<Rect> itemRects;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar(std::string(kGameTitle) +
                      " - a crystal-craft roguelike deckbuilder");
        int row = LINES / 4;
        // The title wears the wheel: one letter per hue, in fifths order.
        {
          const std::string letters = "CHROMA";
          int tw = static_cast<int>(letters.size() * 2 + 6);
          int x = (COLS - tw) / 2;
          mvaddstr(row, x, "◆  ");
          x += 3;
          for (size_t i = 0; i < letters.size(); ++i) {
            attron(colorAttr(wheelPc(static_cast<int>(i) * 2)) | A_BOLD);
            mvaddch(row, x, letters[i]);
            attroff(colorAttr(wheelPc(static_cast<int>(i) * 2)) | A_BOLD);
            x += 2;
          }
          mvaddstr(row, x, " ◆");
        }
        drawRainbowRule(row - 2, (COLS - 40) / 2, 40);
        drawRainbowRule(row + 18, (COLS - 40) / 2, 40);
        std::string tag =
            "Never crafted before? TUTORIAL teaches everything from zero.";
        mvaddstr(row + 2, (COLS - static_cast<int>(displayWidth(tag))) / 2,
                 tag.c_str());
        itemRects.clear();
        for (int i = 0; i < 4; ++i) {
          int y = row + 5 + i * 2;
          int x = (COLS - 26) / 2;
          if (i == selected) attron(pairAttr(kPairSelected, A_REVERSE));
          mvaddstr(y, x, fit(std::string("   ") + items[i], 26).c_str());
          if (i == selected) attroff(pairAttr(kPairSelected, A_REVERSE));
          itemRects.push_back({x, y, 26, 1});
        }
        std::string seedLine =
            opts_.seedProvided
                ? "Seed: " + std::to_string(baseSeed_) + " (fixed)"
                : "Seed: random each run";
        mvaddstr(row + 16, (COLS - static_cast<int>(seedLine.size())) / 2,
                 seedLine.c_str());
        drawButtons(LINES - 1,
                    {{"Select (Enter)", '\n'}, {"Mute (M)", 'm'},
                     {"Quit (Q)", 'q'}},
                    nullptr, true, "");
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey({}, itemRects, &selected, '\n');
      if (ch == KEY_UP) selected = (selected + 3) % 4;
      else if (ch == KEY_DOWN) selected = (selected + 1) % 4;
      else if (ch == '\n' || ch == KEY_ENTER || ch == '\r') return selected;
      else if (ch == 'q' || ch == 'Q') return 3;
    }
  }

  void screenSongbook() {
    int selected = 0;
    std::vector<Rect> rows;
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar("GALLERY - every fired piece this session");
        mvaddstr(2, 3,
                 "Select a piece and press Play. Nothing is lost when a "
                 "Blind fails.");
        rows.clear();
        if (recordings_.empty()) {
          attron(pairAttr(kPairDisabled, A_DIM));
          mvaddstr(5, 3,
                   "No pieces yet. Ignite a Rack and it appears here.");
          attroff(pairAttr(kPairDisabled, A_DIM));
        }
        for (size_t i = 0; i < recordings_.size(); ++i) {
          const Recording& take = recordings_[i];
          int y = 5 + static_cast<int>(i) * 2;
          std::string line = std::to_string(i + 1) + ". " + take.title +
                             "  |  " + take.mapName + "  |  score " +
                             std::to_string(take.score);
          if (static_cast<int>(i) == selected)
            attron(pairAttr(kPairSelected, A_REVERSE));
          mvaddstr(y, 3, fit(line, COLS - 6).c_str());
          if (static_cast<int>(i) == selected)
            attroff(pairAttr(kPairSelected, A_REVERSE));
          rows.push_back({3, y, COLS - 6, 1});
        }
        drawButtons(LINES - 1,
                    {{"Play (P)", 'p'}, {"Back (B)", 'b'}}, &buttons,
                    true, "Up/Down selects a saved piece");
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons, rows, &selected, 0);
      if (ch == KEY_UP && selected > 0) --selected;
      else if (ch == KEY_DOWN && selected + 1 < static_cast<int>(recordings_.size()))
        ++selected;
      else if ((ch == 'p' || ch == 'P') && !recordings_.empty()) {
        const Recording& take = recordings_[selected];
        audio_.play(AudioEngine::synthesizeBoard(take.midis, take.bpm,
                                                  take.subdivisions, true));
      } else if (ch == 'b' || ch == 'B' || ch == 'q' || ch == 'Q' ||
                 ch == 27 || ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
        audio_.stop();
        return;
      }
    }
  }

  void screenHowToPlay() {
    const char* titles[] = {"THE ONE THING YOU ARE MAKING",
                            "HOW TO BUILD ONE SOCKET",
                            "HOW A TURN WORKS",
                            "HOW YOU WIN A BLIND",
                            "WHAT HAPPENS AFTER"};
    const std::vector<std::vector<const char*>> pages = {
        {
            "CHROMA is not a color exam. You are filling a Rack of",
            "sockets, fired left to right, to make one finished piece.",
            "Your first Rack is a single socket; they grow from there.",
            "",
            "ORDER   ✓ Red  →  ▶ Rust  →  · Lime Dusk  →  · Rose",
            "",
            "The Order changes every Blind. It tells you which Blend the",
            "client wants in each socket. You do not need to know why the",
            "colors work together. Follow the marks and listen:",
            "  ✓ = built   ▶ = build this now   · = later",
            "",
            "The chips under the Order show the current recipe: bright =",
            "in your tray, ✓ = already placed, dim ? = not drawn yet.",
        },
        {
            "Look at the CRYSTAL TRAY at the bottom. It is your hand.",
            "Crystals run from the deepest hum on the left to the keenest",
            "on the right. Click one to hear it. That never spends it.",
            "Every crystal is a COLOR (its wheel spoke) and a SIZE (how",
            "deep it hums). Same color, different size = same family.",
            "",
            "A green ▲ under a crystal means the Order's ▶ blend wants it.",
            "Put every ▲ crystal in the ▶ socket. Stack them in the SAME",
            "box.",
            "",
            "Example: the Order says NEXT Red. Green crystals might be Red,",
            "Jade, Rust. Drag all three into socket 1. Three crystals in one",
            "box fire together. That is a Blend - your first finished glow.",
            "The strip under the socket fills with the hue they mix into.",
            "",
            "Press W anytime for the HUE WHEEL: browse every blend shape",
            "and see the exact hue it mixes. H opens the Blend Book.",
            "",
            "AMBER EXTRA means it could decorate a chosen socket later.",
            "Ignore EXTRA until the four Order sockets say DONE.",
        },
        {
            "A TURN is one chance to move crystals from your tray onto the",
            "Rack. You have four Turns per Blind; one Turn sockets up to",
            "five crystals.",
            "",
            "1. Put NEXT crystals in the NEXT socket. They turn YELLOW STAGED.",
            "2. Press PLACE (P). Yellow locks in and the tray refills.",
            "3. The Order moves to the next socket. Repeat.",
            "",
            "STAGED is safe: drag it to another socket or click it to take",
            "it back. After PLACE, a crystal stays until the Blind ends.",
            "",
            "No NEXT crystals in your tray? Stage up to three others and",
            "press DISCARD (D) for fresh ones. Press ? anytime for the",
            "exact Blend name and the colors still missing from your tray.",
            "",
            "TURN SOLVER shows the three strongest paths from this exact",
            "hand. Press A to stage its best path, or ? to read every move",
            "and score. It updates whenever your tray or Rack changes.",
            "",
            "Use TEST (V) whenever you want to fire your unfinished Rack.",
        },
        {
            "When the Order shows DONE on all four sockets, you are ready.",
            "Press TEST (V): you should hear four glows in a row.",
            "Then press IGNITE (Enter). This scores the whole Rack once.",
            "",
            "Fill the whole Order and you earn bonus Points and +1 Mult.",
            "The Order is a FLOOR, not the win: targets rise past what it",
            "pays. Grow a trio into a QUAD, lay a STAIR across the crests,",
            "spread sizes wide - the gap is yours to close, your way.",
            "",
            "Do not try to fill every empty socket. More crystals are not",
            "automatically better. First make the Order say DONE four times.",
            "After that, use EXTRA crystals to grow one Blend, or lay three",
            "stepping crest crystals across nearby sockets - a Stairway.",
            "That is how you enrich the piece without breaking it.",
            "",
            "Boss rules add one wrinkle, but the Order always stays playable.",
        },
        {
            "A RUN is nine Blinds: Small, Big, Boss, then the next Ante.",
            "After each clear, hear your piece loop, calibrate, and shop.",
            "",
            "THE BOSS WIN PLAN is not hidden:",
            "  Ante 1 Boss: fill the Order once on one panel",
            "  Ante 2 Boss: buy Extra Sockets, then fill the Order twice",
            "  Ante 3 Boss: grow the Rack again, then fill it three times",
            "The Shop tells you this before every Boss. Extra Socket is",
            "always in stock. The Rack can grow to 16 sockets.",
            "",
            "Once the Rack is long enough, buy Pattern Upgrades, Crystals,",
            "the Socket Splitter, Charms, and Modules to get stranger.",
            "",
            "Every Order changes, but the gesture stays the same:",
            "  read NEXT → stack green NEXT crystals → PLACE → repeat → IGNITE",
            "",
            "Every firing is saved in the GALLERY. Press B from a Blind or",
            "the main menu to replay your pieces. You are building a shelf.",
            "",
            "Ready? Go back, choose the TUTORIAL, and do it once slowly.",
        },
    };
    int page = 0;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar("HOW TO PLAY " + std::to_string(page + 1) + "/" +
                      std::to_string(pages.size()) + " - " + titles[page]);
        int row = 3;
        for (const char* line : pages[page])
          mvaddstr(row++, 3, fit(line, COLS - 6).c_str());
        std::vector<ButtonHit> buttons;
        std::vector<std::pair<std::string, int>> actions;
        if (page > 0) actions.push_back({"Previous", '['});
        if (page + 1 < static_cast<int>(pages.size()))
          actions.push_back({"Next", ']'});
        else
          actions.push_back({"Back to menu", '\n'});
        drawButtons(LINES - 1, actions, &buttons, true,
                    "Left/Right changes lesson page");
        wnoutrefresh(stdscr);
        doupdate();
        int ch = waitKey(buttons);
        if ((ch == KEY_LEFT || ch == '[') && page > 0) --page;
        else if ((ch == KEY_RIGHT || ch == ']') &&
                 page + 1 < static_cast<int>(pages.size())) ++page;
        else if (page + 1 == static_cast<int>(pages.size()) &&
                 (ch == '\n' || ch == '\r' || ch == KEY_ENTER)) return;
        else if (ch == 'q' || ch == 'Q' || ch == 27) return;
      }
      else {
        readKey();
      }
    }
  }

  // --- Board layout and rendering ------------------------------------------

  int stagedCount(int handIdx) const {
    int count = 0;
    for (const auto& p : staged_) count += (p.handIndex == handIdx);
    return count;
  }

  std::vector<std::vector<DisplayNote>> displayColumns(
      const BoardColumns& merged, const BoardAnalysis& analysis) const {
    const auto& blind = game_->blind;
    std::vector<std::vector<DisplayNote>> cols(merged.size());
    std::set<std::pair<int, int>> scoring;
    for (const auto& v : analysis.vertical)
      if (v)
        for (int i : v->scoringIdx) scoring.insert({v->column, i});
    for (const auto& h : analysis.horizontal)
      for (const auto& ref : h.melody)
        scoring.insert({ref.column, ref.noteIdx});
    for (size_t t = 0; t < merged.size(); ++t) {
      const int committed = static_cast<int>(blind.board[t].size());
      std::vector<int> scoringIdx;
      if (t < analysis.vertical.size() && analysis.vertical[t])
        scoringIdx = analysis.vertical[t]->scoringIdx;
      std::vector<bool> clash = clashFlags(merged[t], scoringIdx);
      for (size_t i = 0; i < merged[t].size(); ++i) {
        const BoardNote& n = merged[t][i];
        DisplayNote d;
        d.midi = n.midi;
        d.mergedIdx = static_cast<int>(i);
        d.staged = static_cast<int>(i) >= committed;
        d.muted = n.muted;
        d.scoring =
            scoring.count({static_cast<int>(t), static_cast<int>(i)}) > 0;
        d.clash = clash[i];
        d.tail = n.sustainTail;
        cols[t].push_back(d);
      }
      std::sort(cols[t].begin(), cols[t].end(),
                [](const DisplayNote& a, const DisplayNote& b) {
                  return a.midi < b.midi;
                });
    }
    return cols;
  }

  std::string beatLabel(int position) const {
    const auto& cfg = game_->run.boardConfig;
    int within = position % cfg.positionsPerMeasure();
    int beat = within / cfg.subdivisions;
    int sub = within % cfg.subdivisions;
    return sub == 0 ? std::to_string(beat + 1) : "&";
  }

  // Draws the centered board block starting at `top`; returns the row below
  // it. Fills columnRects_ and noteHits_.
  int drawBoard(int top, const BoardColumns& merged,
                const BoardAnalysis& analysis) {
    columnRects_.clear();
    noteHits_.clear();
    const auto cols = displayColumns(merged, analysis);
    const int ncols = static_cast<int>(cols.size());
    const int cellW = clampInt((COLS - 6) / std::max(1, ncols) - 1,
                               5, 14);
    const int boardW = ncols * (cellW + 1) + 1;
    const int x0 = std::max(2, (COLS - boardW) / 2 + 1);
    boardLeft_ = x0 - 1;
    boardRight_ = x0 + boardW - 1;

    int tallest = 4;
    for (const auto& c : cols)
      tallest = std::max(tallest, static_cast<int>(c.size()));
    const int height = std::min(tallest, kMaxStackHeight);

    // Beat labels; the cursor beat and any hovered/drag-target beat glow.
    const int perMeasure = game_->run.boardConfig.positionsPerMeasure();
    for (int t = 0; t < ncols; ++t) {
      int x = x0 + t * (cellW + 1);
      std::string label = beatLabel(t);
      if (t % perMeasure == 0 && ncols > perMeasure)
        mvaddstr(top, x - 1, "│");
      bool cur = t == columnCursor_;
      bool hot = hover_ == Hover::Column && hoverColumn_ == t;
      bool loopTarget = assistHint_.familiarProgression &&
                        assistHint_.progressionColumn == t;
      if (cur || hot)
        attron(pairAttr(kPairSelected, A_REVERSE));
      else if (loopTarget)
        attron(pairAttr(kPairScoring, A_BOLD));
      mvaddstr(top, x + (cellW - static_cast<int>(label.size()) - 2) / 2,
               ((cur || hot || loopTarget) ? "[" + label + "]"
                                            : " " + label + " ").c_str());
      if (cur || hot)
        attroff(pairAttr(kPairSelected, A_REVERSE));
      else if (loopTarget)
        attroff(pairAttr(kPairScoring, A_BOLD));
    }

    auto drawBorder = [&](int row, const char* left, const char* mid,
                          const char* right) {
      std::string line = left;
      for (int t = 0; t < ncols; ++t) {
        for (int i = 0; i < cellW; ++i) line += "─";
        line += (t + 1 < ncols) ? mid : right;
      }
      mvaddstr(row, x0 - 1, line.c_str());
    };
    drawBorder(top + 1, "┌", "┬", "┐");
    for (int r = 0; r < height; ++r) {
      int row = top + 2 + r;
      mvaddstr(row, x0 - 1, "│");
      for (int t = 0; t < ncols; ++t) {
        int x = x0 + t * (cellW + 1);
        int idxFromBottom = height - 1 - r;
        std::string cell;
        int attr = 0;
        const bool cutBeat = game_->blind.disabledFrom >= 0 &&
                             t >= game_->blind.disabledFrom;
        if (cutBeat) {
          cell = "✕";
          attr = pairAttr(kPairDisabled, A_DIM);
        } else if (idxFromBottom < static_cast<int>(cols[t].size())) {
          const DisplayNote& n = cols[t][idxFromBottom];
          cell = crystalShort(n.midi);
          if (n.tail) cell = "~" + cell;   // a held glow ringing on
          if (n.clash) cell += "!";        // curdling: costs Points
          else if (!n.scoring) cell += "×";  // non-scoring: worth nothing
          // Scoring crystals glow in their own hue; problems override it.
          if (n.staged)
            attr = pairAttr(kPairSelected, A_REVERSE);
          else if (n.clash)
            attr = pairAttr(kPairWarning, A_BOLD);
          else if (n.tail || n.muted || !n.scoring)
            attr = pairAttr(kPairDisabled, A_DIM);
          else
            attr = colorAttrForMidi(n.midi) | A_BOLD;
          noteHits_.push_back({{x, row, cellW, 1},
                               t,
                               n.mergedIdx,
                               n.midi,
                               n.staged});
        }
        const int cw = static_cast<int>(displayWidth(cell));
        int pad = (cellW - cw) / 2;
        std::string padded = std::string(std::max(0, pad), ' ') + cell +
                             std::string(std::max(0, cellW - pad - cw), ' ');
        if (attr) attron(attr);
        mvaddstr(row, x, padded.c_str());
        if (attr) attroff(attr);
        mvaddstr(row, x + cellW, "│");
      }
    }
    drawBorder(top + 2 + height, "└", "┴", "┘");
    // The GLOW strip: every occupied socket fills with the real mixed hue
    // of its Colors, so the finished Rack reads as a sequence of light.
    const int glowRow = top + 3 + height;
    for (int t = 0; t < ncols; ++t) {
      const bool cutBeat = game_->blind.disabledFrom >= 0 &&
                           t >= game_->blind.disabledFrom;
      if (cutBeat || t >= static_cast<int>(merged.size()) ||
          merged[t].empty())
        continue;
      std::vector<int> pcs;
      std::set<int> uniq;
      for (const auto& n : merged[t]) {
        pcs.push_back(n.pitchClass);
        uniq.insert(n.pitchClass);
      }
      // The socket announces its hand, poker-style: rank word + points,
      // plus a ✕ count for crystals contributing nothing.
      std::string label;
      if (t < static_cast<int>(analysis.vertical.size()) &&
          analysis.vertical[t]) {
        const auto& v = *analysis.vertical[t];
        const int level =
            game_->run.patternLevels[static_cast<int>(v.type)];
        label = rankLabel(v.type) + " " +
                std::to_string(patternPointsAtLevel(v.type, level));
        const int dead = static_cast<int>(merged[t].size()) -
                         static_cast<int>(v.scoringIdx.size());
        if (dead > 0) label += " ✕" + std::to_string(dead);
      } else {
        for (const auto& h : analysis.horizontal)
          if (h.startColumn <= t && t <= h.endColumn) {
            label = rankLabel(h.type);
            break;
          }
      }
      int x = x0 + t * (cellW + 1);
      int attr = glowAttrFor(pcs);
      attron(attr);
      mvaddstr(glowRow, x,
               glowBar(cellW, static_cast<int>(uniq.size()), label).c_str());
      attroff(attr);
    }
    for (int t = 0; t < ncols; ++t)
      columnRects_.push_back(
          {x0 + t * (cellW + 1), top, cellW, height + 4});
    return top + 4 + height;
  }

  bool tutorialNeedsCard(const NoteCard& card) const {
    if (!tutorial_ || tutorialStep_ >= tutorialStepsTotal()) return false;
    const SongMapStep& step = game_->blind.songMap[tutorialStep_];
    for (const auto& family : chordFamilies()) {
      if (family.type != step.type) continue;
      for (int offset : family.offsets)
        if (card.pitchClass == (step.rootPc + offset) % 12) return true;
    }
    return false;
  }


  std::string songMapText(const std::vector<SongMapStep>& map) const {
    std::string text;
    for (size_t i = 0; i < map.size(); ++i) {
      if (i) text += " → ";
      text += colorName(map[i].rootPc);
      if (chordQuality(map[i].type) == ChordQuality::Minor) text += " Dusk";
    }
    return text;
  }

  bool orderStepDone(int i) const {
    const auto& map = game_->blind.songMap;
    const int sub = std::max(1, game_->run.boardConfig.subdivisions);
    const int column = i * sub;
    return column < static_cast<int>(lastAnalysis_.vertical.size()) &&
           lastAnalysis_.vertical[column] &&
           lastAnalysis_.vertical[column]->rootPc == map[i].rootPc &&
           chordQuality(lastAnalysis_.vertical[column]->type) ==
               chordQuality(map[i].type);
  }

  // Order steps currently built on the Rack (committed + staged).
  int orderStepsDone() const {
    int done = 0;
    for (size_t i = 0; i < game_->blind.songMap.size(); ++i)
      done += orderStepDone(static_cast<int>(i));
    return done;
  }

  // The whole puzzle on one centered line: each Order step as its colored
  // name with a single state mark - ✓ built, ▶ build this now, · later.
  void drawOrderLine(int row) {
    const auto& map = game_->blind.songMap;
    if (map.empty()) return;
    const int sub = std::max(1, game_->run.boardConfig.subdivisions);
    struct Seg {
      std::string mark;
      std::string name;
      int pc;
    };
    std::vector<Seg> segs;
    bool anyNow = false;
    for (size_t i = 0; i < map.size(); ++i) {
      const int column = static_cast<int>(i) * sub;
      const bool done = orderStepDone(static_cast<int>(i));
      const bool now =
          !done && ((tutorial_ && tutorialStep_ == static_cast<int>(i)) ||
                    (assistHint_.familiarProgression &&
                     assistHint_.progressionColumn == column));
      anyNow = anyNow || now;
      std::string name = colorName(map[i].rootPc);
      if (chordQuality(map[i].type) == ChordQuality::Minor) name += " Dusk";
      segs.push_back({done ? "✓" : now ? "▶" : "·", name, map[i].rootPc});
    }
    if (!anyNow)
      for (auto& s : segs)
        if (s.mark == "·") { s.mark = "▶"; break; }
    const std::string prefix = "ORDER   ";
    int width = static_cast<int>(prefix.size());
    for (size_t i = 0; i < segs.size(); ++i) {
      width += 2 + static_cast<int>(displayWidth(segs[i].name));
      if (i + 1 < segs.size()) width += 3;  // " → " separator (dim)
    }
    int x = std::max(2, (COLS - width) / 2);
    attron(pairAttr(kPairDisabled, A_DIM));
    mvaddstr(row, x, prefix.c_str());
    attroff(pairAttr(kPairDisabled, A_DIM));
    termHits_.push_back({{x, row, 5, 1}, "order"});
    x += static_cast<int>(prefix.size());
    for (size_t i = 0; i < segs.size(); ++i) {
      const Seg& s = segs[i];
      int markAttr = s.mark == "✓" ? pairAttr(kPairScoring, A_BOLD)
                     : s.mark == "▶" ? A_BOLD
                                     : pairAttr(kPairDisabled, A_DIM);
      attron(markAttr);
      mvaddstr(row, x, s.mark.c_str());
      attroff(markAttr);
      x += 2;
      int nameAttr = colorAttr(s.pc) | (s.mark == "▶" ? A_BOLD : 0) |
                     (s.mark == "✓" ? A_DIM : 0);
      attron(nameAttr);
      mvaddstr(row, x, s.name.c_str());
      attroff(nameAttr);
      colorWordHits_.push_back(
          {{x, row, static_cast<int>(displayWidth(s.name)), 1}, s.pc});
      x += static_cast<int>(displayWidth(s.name));
      if (i + 1 < segs.size()) {
        attron(pairAttr(kPairDisabled, A_DIM));
        mvaddstr(row, x, " → ");
        attroff(pairAttr(kPairDisabled, A_DIM));
        x += 3;
      }
    }
  }

  // The current Order step as chips, not prose: each needed Color painted
  // in its hue with a state mark - green ✓ already in the socket, bright =
  // in your tray, dim ? = not drawn yet. State to read and puzzle over,
  // not steps to follow.
  bool drawRecipeChips(int row) {
    if (!assistHint_.familiarProgression) return false;
    const int col = assistHint_.progressionColumn;
    const PatternType t = assistHint_.progressionType;
    const int root = assistHint_.progressionRoot;
    const ChordFamilyDefinition* fam = nullptr;
    for (const auto& f : chordFamilies())
      if (f.type == t) { fam = &f; break; }
    if (!fam) return false;
    std::set<int> socketPcs;
    if (col >= 0 && col < static_cast<int>(lastMerged_.size()))
      for (const auto& n : lastMerged_[col]) socketPcs.insert(n.pitchClass);
    std::set<int> trayPcs;
    for (const auto& c : game_->blind.hand) trayPcs.insert(c.pitchClass);
    struct Chip { int pc; int state; };  // 0 placed, 1 in tray, 2 missing
    std::vector<Chip> chips;
    for (int off : fam->offsets) {
      const int pc = (root + off) % 12;
      chips.push_back(
          {pc, socketPcs.count(pc) ? 0 : trayPcs.count(pc) ? 1 : 2});
    }
    std::string prefix = "▶ socket " + std::to_string(col + 1) + " · ";
    int width = static_cast<int>(displayWidth(prefix));
    for (size_t i = 0; i < chips.size(); ++i) {
      width += static_cast<int>(colorName(chips[i].pc).size()) + 1;
      if (i + 1 < chips.size()) width += 2;
    }
    int x = std::max(2, (COLS - width) / 2);
    attron(pairAttr(kPairDisabled, A_DIM));
    mvaddstr(row, x, prefix.c_str());
    attroff(pairAttr(kPairDisabled, A_DIM));
    termHits_.push_back(
        {{x, row, static_cast<int>(displayWidth(prefix)), 1}, "chips"});
    x += static_cast<int>(displayWidth(prefix));
    for (size_t i = 0; i < chips.size(); ++i) {
      const std::string name = colorName(chips[i].pc);
      int attr = colorAttr(chips[i].pc) |
                 (chips[i].state == 1 ? A_BOLD : 0) |
                 (chips[i].state == 2 ? A_DIM : 0);
      attron(attr);
      mvaddstr(row, x, name.c_str());
      attroff(attr);
      colorWordHits_.push_back(
          {{x, row, static_cast<int>(name.size()), 1}, chips[i].pc});
      x += static_cast<int>(name.size());
      if (chips[i].state == 0) {
        attron(pairAttr(kPairScoring, A_BOLD));
        mvaddstr(row, x, "✓");
        attroff(pairAttr(kPairScoring, A_BOLD));
      } else if (chips[i].state == 2) {
        attron(pairAttr(kPairDisabled, A_DIM));
        mvaddstr(row, x, "?");
        attroff(pairAttr(kPairDisabled, A_DIM));
      } else {
        mvaddstr(row, x, " ");
      }
      x += 1;
      if (i + 1 < chips.size()) {
        mvaddstr(row, x, "  ");
        x += 2;
      }
    }
    return true;
  }

  void drawBlindHeader() {
    const auto& run = game_->run;
    const auto& blind = game_->blind;
    attron(pairAttr(kPairHeader, A_REVERSE));
    mvaddstr(0, 0, fit(" ", COLS).c_str());
    int x = 1;
    auto seg = [&](const std::string& text, const char* term) {
      mvaddstr(0, x, text.c_str());
      if (term)
        termHits_.push_back(
            {{x, 0, static_cast<int>(displayWidth(text)), 1}, term});
      x += static_cast<int>(displayWidth(text));
    };
    seg("◆ " + std::string(kGameTitle), nullptr);
    seg(" │ ", nullptr);
    seg("ANTE " + std::to_string(run.ante) + "/" +
            std::to_string(kAnteCount),
        "ante");
    seg(" │ ", nullptr);
    seg(blindName(blind.type), "blind");
    seg(" │ ", nullptr);
    seg("TARGET " + std::to_string(blind.target), "target");
    seg(" │ ", nullptr);
    seg("$" + std::to_string(run.money), "money");
    if (audio_.muted()) seg(" │ MUTED", nullptr);
    if (audioFailed_) seg(" (no audio device)", nullptr);
    attroff(pairAttr(kPairHeader, A_REVERSE));
  }

  void drawBlindScreen() {
    erase();
    handRects_.clear();
    instHits_.clear();
    colorWordHits_.clear();
    termHits_.clear();
    const auto& run = game_->run;
    const auto& blind = game_->blind;
    drawBlindHeader();

    // Live analysis of committed + staged notes (cached for hover panels).
    lastMerged_ = game_->boardColumns(staged_);
    lastAnalysis_ = analyzeBoard(lastMerged_);
    assistHint_ = tutorial_ ? Game::BoardHint{} : game_->boardHints(staged_);
    if (tutorial_) {
      assistPlans_.clear();
      plannerInputKey_.clear();
    } else {
      const std::string plannerKey = plannerInputKey();
      if (plannerKey != plannerInputKey_) {
        assistPlans_ = game_->bestTurnPlans(staged_);
        plannerInputKey_ = plannerKey;
      }
    }
    BoardScoreContext ctx;
    ctx.columns = lastMerged_;
    ctx.analysis = lastAnalysis_;
    ctx.config = run.boardConfig;
    ctx.patternLevels.assign(run.patternLevels.begin(),
                             run.patternLevels.end());
    ctx.instruments = run.instruments;
    ctx.bossRule = blind.bossRule;
    ctx.songMap = blind.songMap;
    ScoreBreakdown projected = scoreBoard(ctx);
    lastProjected_ = projected;  // Hover::Score itemizes this

    // Extra breathing room on taller terminals.
    const int pad = std::max(0, (LINES - kMinRows) / 6);

    // Info line, centered and piecewise: every term is hoverable.
    {
      std::string turnsTxt = "TURNS " + std::to_string(blind.turnsLeft) +
                             "/" + std::to_string(kTurnsPerBlind);
      std::string discTxt = "DISCARDS " +
                            std::to_string(blind.discardsLeft) + "/" +
                            std::to_string(kDiscardsPerBlind);
      std::string sockTxt =
          std::to_string(blind.board.size()) +
          (blind.board.size() == 1 ? " socket" : " sockets");
      int total = static_cast<int>(turnsTxt.size() + 5 + discTxt.size() +
                                   5 + sockTxt.size());
      int x = std::max(2, (COLS - total) / 2);
      auto seg = [&](const std::string& text, const char* term) {
        mvaddstr(1, x, text.c_str());
        if (term)
          termHits_.push_back(
              {{x, 1, static_cast<int>(displayWidth(text)), 1}, term});
        x += static_cast<int>(displayWidth(text));
      };
      seg(turnsTxt, "turns");
      seg("  ·  ", nullptr);
      seg(discTxt, "discards");
      seg("  ·  ", nullptr);
      seg(sockTxt, "sockets");
      if (blind.bossRule != BossRuleType::None) {
        std::string rule = std::string("RULE: ") +
                           bossRuleDefinition(blind.bossRule).name;
        if (blind.bossRule == BossRuleType::TheMute)
          rule += " (" + colorName(blind.mutedPc) + " voided)";
        int rx = COLS - static_cast<int>(rule.size()) - 2;
        attron(pairAttr(kPairWarning, A_BOLD));
        mvaddstr(1, rx, rule.c_str());
        attroff(pairAttr(kPairWarning, A_BOLD));
        termHits_.push_back(
            {{rx, 1, static_cast<int>(rule.size()), 1}, "bossrule"});
      }
    }

    // The screen answers exactly three questions, in order, top to bottom:
    // what does the Order want (ORDER line), what should I do right now
    // (GOAL line), and how am I doing (ESTIMATE under the Rack).
    int row = 2 + pad;
    ++row;
    drawOrderLine(row++);
    if (tipDirty_) {
      tip_ = computeTip();
      tipDirty_ = false;
    }
    {
      // Ambient guidance: show state (recipe chips) whenever possible and
      // keep prose for the tutorial, warnings, and edge cases.
      bool anyClash = false;
      for (size_t t = 0; t < lastMerged_.size(); ++t) {
        std::vector<int> sIdx;
        if (lastAnalysis_.vertical[t])
          sIdx = lastAnalysis_.vertical[t]->scoringIdx;
        for (bool f : clashFlags(lastMerged_[t], sIdx))
          anyClash = anyClash || f;
      }
      bool chips = false;
      if (!tutorial_ && !anyClash && staged_.empty())
        chips = drawRecipeChips(row);
      if (!chips) {
        std::string goal = "▶ " + pretty(tip_);
        attron(pairAttr(kPairScoring, A_BOLD));
        mvaddstr(
            row,
            std::max(2, (COLS - static_cast<int>(displayWidth(goal))) / 2),
            fit(goal, COLS - 4).c_str());
        attroff(pairAttr(kPairScoring, A_BOLD));
      }
      ++row;
    }
    if (blind.type == BlindType::Boss) {
      std::string plan = bossPlanText();
      attron(pairAttr(kPairWarning, A_DIM));
      mvaddstr(row,
               std::max(2, (COLS - static_cast<int>(plan.size())) / 2),
               fit(plan, COLS - 4).c_str());
      attroff(pairAttr(kPairWarning, A_DIM));
    }
    ++row;
    ++row;
    const int boardTop = row;
    row = drawBoard(row, lastMerged_, lastAnalysis_);

    // Draw pile: a compact widget in the Rack's right margin - two columns
    // in wheel order, every count in its own hue, zeroes dimmed. On wide
    // Racks with no margin it folds back into the context line below.
    std::map<int, int> drawCounts;
    for (const auto& card : blind.drawPile) drawCounts[card.pitchClass]++;
    const bool drawWidgetFits = COLS - boardRight_ >= 23;
    if (drawWidgetFits) {
      const int wx = boardRight_ + 4;
      // "left" matters: a x0 here means already drawn, not never owned.
      const std::string drawHeadTxt =
          "DRAW " + std::to_string(blind.drawPile.size()) + " left";
      attron(A_BOLD);
      mvaddstr(boardTop, wx, drawHeadTxt.c_str());
      attroff(A_BOLD);
      termHits_.push_back(
          {{wx, boardTop, static_cast<int>(drawHeadTxt.size()) + 10, 1},
           "draw"});
      attron(pairAttr(kPairDisabled, A_DIM));
      mvaddstr(boardTop, wx + static_cast<int>(drawHeadTxt.size()) + 1,
               ("· deck " + std::to_string(game_->run.deck.size())).c_str());
      attroff(pairAttr(kPairDisabled, A_DIM));
      for (int pos = 0; pos < 12; ++pos) {
        const int pc = wheelPc(pos);
        const int cnt = drawCounts.count(pc) ? drawCounts[pc] : 0;
        const int cx = wx + (pos / 6) * 10;
        const int cy = boardTop + 1 + (pos % 6);
        std::string s = colorName(pc) + "×" + std::to_string(cnt);
        int attr = cnt > 0 ? colorAttr(pc) | A_BOLD
                           : pairAttr(kPairDisabled, A_DIM);
        attron(attr);
        mvaddstr(cy, cx, s.c_str());
        attroff(attr);
        colorWordHits_.push_back(
            {{cx, cy, static_cast<int>(s.size()), 1}, pc});
      }
    }

    // The verdict on the last touch, front and center under the Rack.
    if (!popText_.empty() &&
        Clock::now() - popTime_ < std::chrono::seconds(6)) {
      std::string pop = pretty(popText_);
      int px =
          std::max(2, (COLS - static_cast<int>(displayWidth(pop))) / 2);
      if (popRainbow_) {
        drawRainbowText(row, px, pop);
      } else {
        attron(popAttr_ | A_BOLD);
        mvaddstr(row, px, fit(pop, COLS - 4).c_str());
        attroff(popAttr_ | A_BOLD);
      }
    }
    row += 1 + pad;

    // The score, impossible to miss and impossible to misread: what is
    // BANKED (committed sockets, green), what is riding on the staged
    // crystals (yellow - the staging color everywhere), and where the
    // target notch sits, all on one wide bar. The numbers show the WHY:
    // points × mult, and how much the staged crystals would move it.
    {
      BoardScoreContext cctx;
      cctx.columns = game_->boardColumns();
      cctx.analysis = analyzeBoard(cctx.columns);
      cctx.config = run.boardConfig;
      cctx.patternLevels.assign(run.patternLevels.begin(),
                                run.patternLevels.end());
      cctx.instruments = run.instruments;
      cctx.bossRule = blind.bossRule;
      cctx.songMap = blind.songMap;
      ScoreBreakdown banked = scoreBoard(cctx);

      char head[160];
      if (projected.total != banked.total)
        std::snprintf(head, sizeof(head),
                      "BANKED %lld × %lld = %lld    STAGED ▸ %lld    "
                      "TARGET %lld",
                      banked.points, banked.mult, banked.total,
                      projected.total, blind.target);
      else
        std::snprintf(head, sizeof(head),
                      "SCORE %lld × %lld = %lld    TARGET %lld",
                      projected.points, projected.mult, projected.total,
                      blind.target);
      int hx = std::max(
          2, (COLS - static_cast<int>(std::string(head).size())) / 2);
      attron(A_BOLD);
      mvaddstr(row, hx, head);
      attroff(A_BOLD);
      termHits_.push_back(
          {{hx, row, static_cast<int>(std::string(head).size()), 1},
           "scorehead"});
      ++row;

      const int barW = clampInt(COLS / 2, 24, 60);
      const long long scale =
          std::max({blind.target, projected.total, 1LL});
      const int lockedFill =
          static_cast<int>(banked.total * barW / scale);
      const int stagedFill =
          static_cast<int>(projected.total * barW / scale);
      int targetPos =
          static_cast<int>(blind.target * barW / scale);
      targetPos = clampInt(targetPos, 0, barW - 1);
      const int bx = std::max(2, (COLS - barW) / 2);
      estimateRect_ = {bx, row, barW, 1};
      for (int i = 0; i < barW; ++i) {
        int attr;
        const char* glyph;
        if (i < lockedFill) {
          glyph = "█";
          attr = pairAttr(kPairScoring, A_BOLD);
        } else if (i < stagedFill) {
          glyph = "█";
          attr = pairAttr(kPairStaged, A_BOLD);
        } else {
          glyph = "░";
          attr = pairAttr(kPairDisabled, A_DIM);
        }
        if (i == targetPos) {
          glyph = "┃";
          attr = projected.total >= blind.target
                     ? pairAttr(kPairScoring, A_BOLD)
                     : pairAttr(kPairWarning, A_BOLD);
        }
        attron(attr);
        mvaddstr(row, bx + i, glyph);
        attroff(attr);
      }
      ++row;
    }

    // Modules: one dim line of run context, hoverable. The draw pile only
    // joins this line when the right-margin widget didn't fit.
    {
      std::string modulesHead = "MODULES: ";
      int lineW = static_cast<int>(modulesHead.size());
      if (run.instruments.empty()) lineW += 4;
      for (size_t i = 0; i < run.instruments.size(); ++i)
        lineW += static_cast<int>(
                     std::string(instrumentDefinition(run.instruments[i]).name)
                         .size()) +
                 (i + 1 < run.instruments.size() ? 2 : 0);
      std::string drawHead =
          "DRAW " + std::to_string(blind.drawPile.size()) + ": ";
      if (!drawWidgetFits) {
        lineW += 3 + static_cast<int>(drawHead.size());
        for (const auto& [pc, count] : drawCounts)
          lineW += static_cast<int>(colorName(pc).size()) + 2 +
                   (count > 9 ? 2 : 1);
      }
      int x = std::max(2, (COLS - lineW) / 2);
      attron(pairAttr(kPairDisabled, A_DIM));
      mvaddstr(row, x, modulesHead.c_str());
      attroff(pairAttr(kPairDisabled, A_DIM));
      termHits_.push_back(
          {{x, row, static_cast<int>(modulesHead.size()), 1}, "modules"});
      x += static_cast<int>(modulesHead.size());
      if (run.instruments.empty()) {
        attron(pairAttr(kPairDisabled, A_DIM));
        mvaddstr(row, x, "none");
        attroff(pairAttr(kPairDisabled, A_DIM));
        x += 4;
      }
      for (size_t i = 0; i < run.instruments.size(); ++i) {
        std::string name = instrumentDefinition(run.instruments[i]).name;
        attron(pairAttr(kPairInstrument, A_BOLD));
        mvaddstr(row, x, name.c_str());
        attroff(pairAttr(kPairInstrument, A_BOLD));
        instHits_.push_back({{x, row, static_cast<int>(name.size()), 1},
                             run.instruments[i]});
        x += static_cast<int>(name.size());
        if (i + 1 < run.instruments.size()) {
          mvaddstr(row, x, ", ");
          x += 2;
        }
      }
      if (!drawWidgetFits) {
        attron(pairAttr(kPairDisabled, A_DIM));
        mvaddstr(row, x, ("   " + drawHead).c_str());
        attroff(pairAttr(kPairDisabled, A_DIM));
        x += 3 + static_cast<int>(drawHead.size());
        for (const auto& [pc, count] : drawCounts) {
          std::string chunk =
              colorName(pc) + "×" + std::to_string(count) + " ";
          if (x + static_cast<int>(displayWidth(chunk)) >= COLS - 2) break;
          attron(colorAttr(pc));
          mvaddstr(row, x, chunk.c_str());
          attroff(colorAttr(pc));
          x += static_cast<int>(displayWidth(chunk));
        }
        if (blind.drawPile.empty()) {
          attron(pairAttr(kPairDisabled, A_DIM));
          mvaddstr(row, x, "empty");
          attroff(pairAttr(kPairDisabled, A_DIM));
        }
      }
    }
    row += 1 + pad;

    // Amber EXTRA marks appear only after the Order is filled: while the
    // Order is open, the only guidance on screen is the green NEXT route.
    const bool orderDone =
        !blind.songMap.empty() &&
        orderStepsDone() == static_cast<int>(blind.songMap.size());
    std::vector<bool> growsBeat(blind.hand.size(), false);
    if (orderDone && columnCursor_ >= 0 &&
        columnCursor_ < static_cast<int>(lastMerged_.size()) &&
        !lastMerged_[columnCursor_].empty() &&
        lastMerged_[columnCursor_].size() <
            static_cast<size_t>(kMaxStackHeight)) {
      BoardColumns curCol(1, lastMerged_[columnCursor_]);
      auto curAnalysis = analyzeBoard(curCol);
      long long cur =
          curAnalysis.vertical[0]
              ? patternDefinition(curAnalysis.vertical[0]->type).basePoints
              : 0;
      for (size_t i = 0; i < blind.hand.size(); ++i) {
        const NoteCard& card = blind.hand[i];
        BoardNote bn;
        bn.cardId = card.id;
        bn.pitchClass = card.pitchClass;
        bn.midi = card.midi();
        BoardColumns trial(1, lastMerged_[columnCursor_]);
        trial[0].push_back(bn);
        auto one = analyzeBoard(trial);
        if (one.vertical[0] &&
            patternDefinition(one.vertical[0]->type).basePoints > cur)
          growsBeat[i] = true;
      }
    }

    // The tray is sorted deep-to-keen, so its spatial layout quietly
    // teaches register: left crystals hum low, right crystals hum high.
    const int cardW = clampInt((COLS - 4) / kHandSize, 9, 14);
    const int handX = std::max(2, (COLS - kHandSize * cardW) / 2);
    ++row;
    const auto handOrder = orderedHandIndices();
    for (size_t slot = 0; slot < handOrder.size(); ++slot) {
      const int i = handOrder[slot];
      const NoteCard& card = blind.hand[i];
      int x = handX + static_cast<int>(slot) * cardW;
      int count = stagedCount(i);
      bool mutedCard = blind.bossRule == BossRuleType::TheMute &&
                       card.pitchClass == blind.mutedPc;
      bool hot = hover_ == Hover::Card &&
                 hoverCard_ == i;
      bool guided = tutorialNeedsCard(card);
      bool loopCard = std::find(assistHint_.progressionCards.begin(),
                                assistHint_.progressionCards.end(), i) !=
                      assistHint_.progressionCards.end();
      int attr = 0;
      if (count > 0 || dragCard_ == i)
        attr = pairAttr(kPairSelected, A_REVERSE);
      else if (hot)
        attr = A_REVERSE;
      else if (guided || loopCard)
        attr = pairAttr(kPairScoring, A_BOLD);
      else if (growsBeat[i])
        attr = pairAttr(kPairWarning, A_BOLD);
      else if (mutedCard)
        attr = pairAttr(kPairDisabled, A_DIM);
      else
        attr = colorAttr(card.pitchClass) | A_BOLD;
      // The crystal itself: a size GAUGE in its hue - a five-cell bar that
      // fills with depth, so Huge reads full and Wee reads nearly empty.
      // It stays colored even when the label row is marked, so the color
      // identity never disappears behind UI state.
      {
        int fill = card.octave <= 2   ? 5
                   : card.octave == 3 ? 4
                   : card.octave == 4 ? 3
                   : card.octave == 5 ? 2
                                      : 1;
        std::string gauge;
        for (int g = 0; g < 5; ++g) gauge += g < fill ? "█" : "░";
        // Beside the gauge, the quiet truth in small grey: the real note.
        std::string aka = pretty(noteName(card.midi()));
        const int total = 5 + 1 + static_cast<int>(displayWidth(aka));
        const int gx =
            x + std::max(0, (cardW - 1 - total) / 2);
        attron(colorAttr(card.pitchClass) | A_BOLD);
        mvaddstr(row, gx, gauge.c_str());
        attroff(colorAttr(card.pitchClass) | A_BOLD);
        attron(pairAttr(kPairDisabled, A_DIM));
        mvaddstr(row, gx + 6, aka.c_str());
        attroff(pairAttr(kPairDisabled, A_DIM));
      }
      attron(attr);
      mvaddstr(row + 1, x,
               fit("[" + cardLabel(card) + "]", cardW - 1).c_str());
      attroff(attr);
      handRects_.push_back({{x, row, cardW - 1, 2}, i});

      // State as glyphs, not words: ▸n = staged into socket n (yellow),
      // ▲ = the Order wants it now (green), + = optional upgrade (amber),
      // ◆ = keyboard cursor.
      std::string marker;
      int markerAttr = 0;
      if (raised_.count(i)) marker += "◉ ";
      for (const auto& p : staged_)
        if (p.handIndex == i)
          marker += "▸" + std::to_string(p.column + 1) + " ";
      if (!marker.empty()) {
        markerAttr = raised_.count(i) && staged_.empty()
                         ? A_BOLD
                         : pairAttr(kPairStaged, A_BOLD);
      } else if (guided || loopCard) {
        marker = "▲";
        markerAttr = pairAttr(kPairScoring, A_BOLD);
      } else if (growsBeat[i]) {
        marker = "+";
        markerAttr = pairAttr(kPairWarning, A_BOLD);
      }
      if (i == handCursor_ && marker.empty()) {
        marker = "◆";
        markerAttr = A_BOLD;
      }
      {
        int mpad =
            (cardW - 1 - static_cast<int>(displayWidth(marker))) / 2;
        std::string centered =
            std::string(std::max(0, mpad), ' ') + marker;
        attron(markerAttr);
        mvaddstr(row + 2, x, fit(centered, cardW - 1).c_str());
        attroff(markerAttr);
      }
    }
    row += 3 + pad;

    // The log is quiet by default: one dim notice with the latest message.
    // L opens the full history in this space.
    if (showLog_) {
      const int logRows = LINES - 2 - row;
      attron(pairAttr(kPairDisabled, A_DIM));
      mvaddstr(row, 2, "LOG (L hides)");
      attroff(pairAttr(kPairDisabled, A_DIM));
      int start =
          std::max(0, static_cast<int>(log_.size()) - (logRows - 1));
      for (int i = start; i < static_cast<int>(log_.size()); ++i)
        mvaddstr(row + 1 + (i - start), 2,
                 fit(pretty(log_[i]), COLS - 4).c_str());
    } else if (!log_.empty()) {
      std::string notice = pretty(log_.back());
      attron(pairAttr(kPairDisabled, A_DIM));
      mvaddstr(row,
               std::max(2, (COLS - static_cast<int>(displayWidth(notice))) / 2),
               fit(notice, COLS - 4).c_str());
      attroff(pairAttr(kPairDisabled, A_DIM));
    }

    if (COLS >= 112) {
      drawButtons(LINES - 1,
                  {{"Place (P)", 'p'},
                   {"Test (V)", 'v'},
                   {"Ignite (Enter)", '\n'},
                   {"Discard (D)", 'd'},
                   {"Hint (?)", '?'},
                   {"Menu (Q)", 'q'}},
                  &blindButtons_, true,
                  "click cards to multi-select · A best · H book · W wheel · B gallery · L log");
    } else {
      drawButtons(LINES - 1,
                  {{"Place", 'p'},
                   {"Test", 'v'},
                   {"Ignite", '\n'},
                   {"Discard", 'd'},
                   {"Hint", '?'},
                   {"Menu", 'q'}},
                  &blindButtons_, true,
                  "A best · H book · W wheel · B gallery · L log");
    }

    // Region bounds for the walkthrough spotlight.
    boardRect_ = {0, 0, 0, 0};
    if (!columnRects_.empty()) {
      int x2 = 0, y2 = 0;
      boardRect_ = {9999, 9999, 0, 0};
      for (const auto& e : columnRects_) {
        boardRect_.x = std::min(boardRect_.x, e.x);
        boardRect_.y = std::min(boardRect_.y, e.y);
        x2 = std::max(x2, e.x + e.w);
        y2 = std::max(y2, e.y + e.h);
      }
      boardRect_.w = x2 - boardRect_.x;
      boardRect_.h = y2 - boardRect_.y;
    }
    rollRect_ = {0, 0, 0, 0};
    if (!handRects_.empty()) {
      int x2 = 0, y2 = 0;
      rollRect_ = {9999, 9999, 0, 0};
      for (const auto& e : handRects_) {
        rollRect_.x = std::min(rollRect_.x, e.r.x);
        rollRect_.y = std::min(rollRect_.y, e.r.y);
        x2 = std::max(x2, e.r.x + e.r.w);
        y2 = std::max(y2, e.r.y + e.r.h + 1);
      }
      rollRect_.w = x2 - rollRect_.x;
      rollRect_.h = y2 - rollRect_.y;
    }

    drawDragGhost();
    drawHoverPanel();
    drawWalkOverlay();
    wnoutrefresh(stdscr);
    doupdate();
  }

  // --- Hover panel and drag ghost ------------------------------------------

  void drawDragGhost() {
    if (!dragMoved_ || mouseY_ < 0) return;
    int midi = -1;
    if (dragCard_ >= 0 &&
        dragCard_ < static_cast<int>(game_->blind.hand.size()))
      midi = game_->blind.hand[dragCard_].midi();
    else if (dragPlacement_ >= 0 &&
             dragPlacement_ < static_cast<int>(staged_.size()))
      midi = game_->blind.hand[staged_[dragPlacement_].handIndex].midi();
    if (midi < 0) return;
    std::string label = "[" + crystalShort(midi) + "]";
    int x = clampInt(mouseX_ - 2, 0,
                     COLS - static_cast<int>(displayWidth(label)));
    int y = clampInt(mouseY_, 1, LINES - 2);
    attron(pairAttr(kPairSelected, A_REVERSE) | A_BOLD);
    mvaddstr(y, x, label.c_str());
    attroff(pairAttr(kPairSelected, A_REVERSE) | A_BOLD);
  }

  std::vector<std::string> hoverLines() {
    std::vector<std::string> lines;
    switch (hover_) {
      case Hover::Card: {
        if (hoverCard_ < 0 ||
            hoverCard_ >= static_cast<int>(game_->blind.hand.size()))
          break;
        const NoteCard& card = game_->blind.hand[hoverCard_];
        std::string title = crystalName(card.midi());
        if (card.effect)
          title += std::string(" - ") + noteEffectDefinition(*card.effect).name;
        lines.push_back(title);
        if (card.effect)
          lines.push_back(noteEffectDefinition(*card.effect).description);
        if (card.basePoints > 0)
          lines.push_back("Polished: +" + std::to_string(card.basePoints) +
                          " Points whenever it scores.");
        if (game_->blind.bossRule == BossRuleType::TheMute &&
            card.pitchClass == game_->blind.mutedPc)
          lines.push_back("Voided by THE VOID: adds no Points, Charms off.");
        const int pc = card.pitchClass;
        lines.push_back(
            "As a base: BRIGHT TRIO = " +
            colorRecipe(PatternType::MajorTriad, pc) +
            "  DUSK TRIO = " + colorRecipe(PatternType::MinorTriad, pc));
        lines.push_back(
            "BOLD QUAD = " + colorRecipe(PatternType::DominantSeventh, pc) +
            "  (stack them in one socket)");
        // Planning: what the Order will want later, so holding or
        // discarding this crystal becomes a deliberate move.
        {
          const auto& map = game_->blind.songMap;
          const int sub = std::max(1, game_->run.boardConfig.subdivisions);
          for (size_t s = 0; s < map.size(); ++s) {
            if (orderStepDone(static_cast<int>(s))) continue;
            bool wanted = false;
            for (const auto& f : chordFamilies()) {
              if (f.type != map[s].type) continue;
              for (int off : f.offsets)
                wanted = wanted ||
                         (map[s].rootPc + off) % 12 == card.pitchClass;
            }
            if (wanted) {
              lines.push_back("The Order will want this Color in socket " +
                              std::to_string(s * sub + 1) + ".");
              break;
            }
          }
        }
        if (raised_.count(hoverCard_))
          lines.push_back("◉ selected: drag any selected crystal to move "
                          "the whole group, or Discard (D) swaps them all.");
        if (stagedCount(hoverCard_) > 0)
          lines.push_back("▸ staged: sits yellow in its socket until you "
                          "Place (P) - or take it back.");
        else if (tutorialNeedsCard(card) ||
                 std::find(assistHint_.progressionCards.begin(),
                           assistHint_.progressionCards.end(), hoverCard_) !=
                     assistHint_.progressionCards.end())
          lines.push_back("▲ the Order's current blend uses this crystal.");
        lines.push_back("Drag into a socket to place (or Space).");
        lines.push_back("♪ " + noteName(card.midi()));
        break;
      }
      case Hover::Note: {
        const NoteHit& n = hoverNote_;
        std::string title = crystalName(n.midi) + " in socket " +
                            std::to_string(n.column + 1) +
                            (n.staged ? " (staged)" : " (placed)");
        lines.push_back(title);
        bool scores = false;
        if (n.column < static_cast<int>(lastAnalysis_.vertical.size()) &&
            lastAnalysis_.vertical[n.column]) {
          const auto& v = *lastAnalysis_.vertical[n.column];
          if (std::find(v.scoringIdx.begin(), v.scoringIdx.end(),
                        n.mergedIdx) != v.scoringIdx.end()) {
            scores = true;
            lines.push_back("Scores in " +
                            patternDisplayName(v.type, v.rootPc) + ".");
          }
        }
        for (const auto& h : lastAnalysis_.horizontal)
          for (const auto& ref : h.melody)
            if (ref.column == n.column && ref.noteIdx == n.mergedIdx) {
              scores = true;
              lines.push_back("Crest crystal of " +
                              patternDisplayName(h.type, h.rootPc) + ".");
            }
        {
          std::vector<int> sIdx;
          if (n.column < static_cast<int>(lastAnalysis_.vertical.size()) &&
              lastAnalysis_.vertical[n.column])
            sIdx = lastAnalysis_.vertical[n.column]->scoringIdx;
          auto clash = clashFlags(lastMerged_[n.column], sIdx);
          if (n.mergedIdx < static_cast<int>(clash.size()) &&
              clash[n.mergedIdx])
            lines.push_back("SMEARING: a touching color crowds this "
                            "socket - it COSTS Points. Move or cover it.");
        }
        if (!scores)
          lines.push_back("Not scoring: outside every recognized Pattern.");
        {
          const BoardNote& raw = lastMerged_[n.column][n.mergedIdx];
          if (raw.sustainTail)
            lines.push_back("A lingering glow from an earlier socket: it "
                            "forms Blends but pays Points only once.");
        }
        {
          const int pc = ((n.midi % 12) + 12) % 12;
          lines.push_back("From " + colorName(pc) + ": BRIGHT TRIO = " +
                          colorRecipe(PatternType::MajorTriad, pc) +
                          " · DUSK = " +
                          colorRecipe(PatternType::MinorTriad, pc));
        }
        if (n.staged)
          lines.push_back("Drag it to another socket, or click to take it "
                          "back into your tray.");
        else
          lines.push_back("Locked in for this Blind.");
        lines.push_back("♪ " + noteName(n.midi));
        break;
      }
      case Hover::Inst: {
        const auto& def = instrumentDefinition(hoverInst_);
        lines.push_back(def.name);
        lines.push_back(def.description);
        // Each Module also carries its craft wisdom: WHY this pays is a
        // real principle of making pieces that sound good.
        switch (hoverInst_) {
          case InstrumentType::Piano:
            lines.push_back("Why: Bright and Dusk are the two moods every "
                            "finished piece leans on.");
            break;
          case InstrumentType::Harp:
            lines.push_back("Why: lines carry a piece forward; stacks make "
                            "it stand still.");
            break;
          case InstrumentType::UprightBass:
            lines.push_back("Why: a deep crystal under a Blend grounds "
                            "everything above it.");
            break;
          case InstrumentType::Organ:
            lines.push_back("Why: thick stacks roar - and flatten a piece "
                            "if every socket roars.");
            break;
          case InstrumentType::Minimalist:
            lines.push_back("Why: space is a material. One crystal can say "
                            "more than nine.");
            break;
          case InstrumentType::Octaver:
            lines.push_back("Why: doubling a color thickens its voice "
                            "without changing the recipe.");
            break;
          case InstrumentType::GrandPiano:
            lines.push_back("Why: spread the sizes and a Blend opens up "
                            "like a room.");
            break;
          case InstrumentType::Looper:
            lines.push_back("Why: repetition is structure - hearing it "
                            "again is what makes it a piece.");
            break;
          default:
            break;
        }
        break;
      }
      case Hover::Word: {
        const int pc = hoverPc_;
        const int pos = wheelPos(pc);
        lines.push_back(colorName(pc) + " - one of the twelve Colors");
        lines.push_back("Rings with " + colorName((pos + 7) % 12) +
                        " and " + colorName((pos + 5) % 12) +
                        " - its strong partners across the wheel.");
        lines.push_back("Smears against " + colorName((pos + 1) % 12) +
                        " and " + colorName((pos + 11) % 12) +
                        " - touching colors crowd each other.");
        lines.push_back("BRIGHT TRIO = " +
                        colorRecipe(PatternType::MajorTriad, pc) +
                        " · DUSK = " +
                        colorRecipe(PatternType::MinorTriad, pc));
        lines.push_back("BOLD QUAD = " +
                        colorRecipe(PatternType::DominantSeventh, pc));
        {
          int tray = 0, pile = 0, rack = 0;
          for (const auto& c : game_->blind.hand) tray += c.pitchClass == pc;
          for (const auto& c : game_->blind.drawPile)
            pile += c.pitchClass == pc;
          for (const auto& col : game_->blind.board)
            for (const auto& c : col) rack += c.pitchClass == pc;
          lines.push_back("Copies - tray " + std::to_string(tray) +
                          " · draw " + std::to_string(pile) + " · rack " +
                          std::to_string(rack));
        }
        lines.push_back("♪ the note " + pitchClassName(pc) +
                        " - ring partners are fifths, touching colors "
                        "are semitones");
        break;
      }
      case Hover::Term: {
        const std::string& k = hoverTermKey_;
        if (k == "ante") {
          lines.push_back("ANTE - one round of three Blinds");
          lines.push_back("Small, then Big, then a Boss. Clear all three "
                          "Antes and the run is won.");
        } else if (k == "blind") {
          lines.push_back("BLIND - one build-and-score challenge");
          lines.push_back("You get 4 Turns to fill the Rack, then it fires "
                          "ONCE. Beat the TARGET or the run ends.");
          lines.push_back("Boss Blinds add one twist rule.");
        } else if (k == "target") {
          lines.push_back("TARGET - the score this Blind demands");
          lines.push_back("The ┃ notch on the score bar marks it. Beat it "
                          "and you keep going, with pay.");
        } else if (k == "money") {
          lines.push_back("$ - money for the Shop between Blinds");
          lines.push_back("Clears pay $3-5, plus $1 for every unused Turn. "
                          "Spent on Modules, Charms, and crystals.");
        } else if (k == "turns") {
          lines.push_back("TURNS - your chances to Place");
          lines.push_back("One Turn commits up to 5 staged crystals to the "
                          "Rack, then the tray refills.");
          lines.push_back("Unused Turns pay $1 each at Ignite.");
        } else if (k == "discards") {
          lines.push_back("DISCARDS - swap crystals you don't want");
          lines.push_back("Select crystals (click ◉, or stage them), press "
                          "D: they leave, fresh ones arrive.");
          lines.push_back("Costs no Turn. Three per Blind.");
        } else if (k == "sockets") {
          lines.push_back("SOCKETS - the Rack's slots, fired left to right");
          lines.push_back("Crystals stacked in one socket fire together as "
                          "a Blend. Empty sockets are gaps of silence.");
        } else if (k == "order") {
          lines.push_back("ORDER - the client's requested Blends, in "
                          "sequence");
          lines.push_back("✓ built · ▶ build this now · dim = later.");
          lines.push_back("Filling the whole Order pays bonus Points and "
                          "+1 Mult - a booster. Anything strong scores.");
        } else if (k == "chips") {
          lines.push_back("The current step's recipe");
          lines.push_back("bright = in your tray now · ✓ = already in the "
                          "socket · dim ? = not drawn yet.");
        } else if (k == "scorehead") {
          lines.push_back("SCORE = Points × Mult");
          lines.push_back("BANKED (green) is locked in from placed sockets. "
                          "STAGED ▸ is what the yellow crystals would add.");
          lines.push_back("Hover the bar below for every reason why.");
        } else if (k == "draw") {
          lines.push_back("DRAW - what is still in the pile");
          lines.push_back("These colors can appear in future hands. ×0 "
                          "means already drawn - in your tray, on the Rack, "
                          "or spent - not missing.");
          lines.push_back("deck = everything you own; the Shop shows it "
                          "in full.");
        } else if (k == "modules") {
          lines.push_back("MODULES - permanent scoring machines");
          lines.push_back("Bought in the Shop, 5 slots, active every "
                          "Blind. Hover each one for its rule.");
        } else if (k == "bossrule") {
          lines.push_back("BOSS RULE - this Blind's one twist");
          if (game_->blind.bossRule != BossRuleType::None)
            lines.push_back(
                bossRuleDefinition(game_->blind.bossRule).description);
          lines.push_back("Every Boss brings a different one. It lasts "
                          "only this Blind.");
        }
        break;
      }
      case Hover::Score: {
        lines.push_back("WHY THIS SCORE");
        const auto& evs = lastProjected_.events;
        const size_t cap = 13;
        if (evs.size() <= cap + 1) {
          for (const auto& e : evs) lines.push_back(e.label);
        } else {
          for (size_t i = 0; i + 1 < cap; ++i) lines.push_back(evs[i].label);
          lines.push_back("…");
          lines.push_back(evs.back().label);  // TOTAL
        }
        break;
      }
      case Hover::Column: {
        int t = hoverColumn_;
        lines.push_back("Socket " + std::to_string(t + 1));
        if (game_->blind.disabledFrom >= 0 &&
            t >= game_->blind.disabledFrom) {
          lines.push_back("THE SEAL closed this socket: nothing can be "
                          "placed here this Blind.");
          break;
        }
        if (t >= 0 && t < static_cast<int>(lastAnalysis_.vertical.size()) &&
            lastAnalysis_.vertical[t]) {
          const auto& v = *lastAnalysis_.vertical[t];
          int level = game_->run.patternLevels[static_cast<int>(v.type)];
          lines.push_back(patternDisplayName(v.type, v.rootPc) + " LV " +
                          std::to_string(level) + ": " +
                          std::to_string(patternPointsAtLevel(v.type, level)) +
                          " PTS, " +
                          std::to_string(patternMultAtLevel(v.type, level)) +
                          " Mult.");
          // Every name on screen explains itself on hover.
          lines.push_back(patternExplanation(v.type));
          if (isChordPattern(v.type))
            lines.push_back("Recipe: " + colorRecipe(v.type, v.rootPc));
          const int dead = static_cast<int>(lastMerged_[t].size()) -
                           static_cast<int>(v.scoringIdx.size());
          if (dead > 0)
            lines.push_back(std::to_string(dead) +
                            " spare crystal(s) here score nothing.");
        } else if (t >= 0 && !lastMerged_[t].empty()) {
          lines.push_back("Crystals here feed the crest line only.");
        } else {
          lines.push_back("Empty: a gap. Drop a crystal here to fill it.");
        }
        if (t >= 0 && t < static_cast<int>(lastMerged_.size())) {
          int missing, root;
          PatternType type;
          if (triadCompletion(lastMerged_[t], &missing, &type, &root))
            lines.push_back("Add a " + colorName(missing) +
                            " (any size) to complete " +
                            colorName(root) + " " + patternName(type) + "!");
        }
        // Every socket hover is a recipe card: the one-crystal growths from
        // the blend that is already here.
        if (t >= 0 && t < static_cast<int>(lastAnalysis_.vertical.size()) &&
            lastAnalysis_.vertical[t] &&
            isChordPattern(lastAnalysis_.vertical[t]->type)) {
          const auto& v = *lastAnalysis_.vertical[t];
          auto grows = growthOptions(v.type, v.rootPc);
          std::string g;
          for (size_t k = 0; k < grows.size() && k < 3; ++k)
            g += (g.empty() ? std::string() : std::string(" · ")) + "+ " +
                 colorName(grows[k].first) + " → " +
                 patternName(grows[k].second);
          if (!g.empty()) lines.push_back("Grow it: " + g);
        }
        lines.push_back("Double-click to place the selected crystal.");
        if (t >= 0 && t < static_cast<int>(lastAnalysis_.vertical.size()) &&
            lastAnalysis_.vertical[t]) {
          const auto& v = *lastAnalysis_.vertical[t];
          std::string aka = musicalName(v.type, v.rootPc);
          if (!aka.empty()) lines.push_back("♪ " + aka);
        }
        break;
      }
      default:
        break;
    }
    return lines;
  }

  void drawHoverPanel() {
    if (hover_ == Hover::None || dragCard_ >= 0 || dragPlacement_ >= 0)
      return;
    auto raw = hoverLines();
    if (raw.empty()) return;
    const int innerW = std::min(46, COLS - 6);
    std::vector<std::string> lines;
    for (size_t i = 0; i < raw.size(); ++i)
      for (auto& l : wrapText(raw[i], innerW)) lines.push_back(l);
    int w = 0;
    for (const auto& l : lines) w = std::max(w, static_cast<int>(l.size()));
    w += 4;
    int h = static_cast<int>(lines.size()) + 2;
    int x = clampInt(mouseX_ + 2, 1, COLS - w - 1);
    int y = mouseY_ + 1;
    if (y + h > LINES - 1) y = std::max(1, mouseY_ - h);
    std::string top = "┌", bottom = "└";
    for (int i = 0; i < w - 2; ++i) { top += "─"; bottom += "─"; }
    top += "┐";
    bottom += "┘";
    mvaddstr(y, x, top.c_str());
    for (size_t i = 0; i < lines.size(); ++i) {
      std::string body = pretty(lines[i]);
      // ♪-prefixed lines are footnotes: the real musical name, small and
      // grey, never colored - a clue, not a lesson.
      const bool footnote = body.compare(0, 3, "♪") == 0;
      if (footnote) attron(pairAttr(kPairDisabled, A_DIM));
      mvaddstr(y + 1 + static_cast<int>(i), x,
               ("│ " + fit(body, w - 4) + " │").c_str());
      if (footnote) {
        attroff(pairAttr(kPairDisabled, A_DIM));
        continue;
      }
      // Repaint the body so every Color word wears its hue; the title stays
      // bold on top of that.
      drawColorWords(y + 1 + static_cast<int>(i), x + 2, body);
      if (i == 0) {
        attron(A_BOLD);
        mvaddstr(y + 1, x + 2, pretty(lines[0]).c_str());
        attroff(A_BOLD);
        drawColorWords(y + 1, x + 2, pretty(lines[0]));
      }
    }
    mvaddstr(y + h - 1, x, bottom.c_str());
  }

  void updateHover(int mx, int my) {
    mouseX_ = mx;
    mouseY_ = my;
    hover_ = Hover::None;
    for (const auto& hand : handRects_)
      if (hand.r.contains(mx, my)) {
        hover_ = Hover::Card;
        hoverCard_ = hand.handIndex;
        return;
      }
    for (const auto& n : noteHits_)
      if (n.r.contains(mx, my)) {
        hover_ = Hover::Note;
        hoverNote_ = n;
        return;
      }
    for (const auto& inst : instHits_)
      if (inst.r.contains(mx, my)) {
        hover_ = Hover::Inst;
        hoverInst_ = inst.type;
        return;
      }
    for (const auto& [r, pc] : colorWordHits_)
      if (r.contains(mx, my)) {
        hover_ = Hover::Word;
        hoverPc_ = pc;
        return;
      }
    for (const auto& [r, key] : termHits_)
      if (r.contains(mx, my)) {
        hover_ = Hover::Term;
        hoverTermKey_ = key;
        return;
      }
    for (size_t t = 0; t < columnRects_.size(); ++t)
      if (columnRects_[t].contains(mx, my)) {
        hover_ = Hover::Column;
        hoverColumn_ = static_cast<int>(t);
        return;
      }
    if (estimateRect_.contains(mx, my)) {
      hover_ = Hover::Score;
      return;
    }
  }

  // --- Blind gameplay ------------------------------------------------------

  void stageAt(int handIdx, int column) {
    if (handIdx < 0 ||
        handIdx >= static_cast<int>(game_->blind.hand.size()))
      return;
    if (tutorial_ && tutorialStep_ < tutorialStepsTotal()) {
      const int targetColumn = tutorialStep_ *
                               std::max(1, game_->run.boardConfig.subdivisions);
      if (column != targetColumn) {
        pushLog("GUIDED ANTE: build socket " +
                std::to_string(targetColumn + 1) + " first.");
        return;
      }
      if (!tutorialNeedsCard(game_->blind.hand[handIdx])) {
        pushLog("GUIDED ANTE: use a green NEXT crystal. Extras come later.");
        return;
      }
    }
    std::vector<Placement> trial = staged_;
    trial.push_back({handIdx, column});
    std::string err;
    if (!game_->validatePlacements(trial, &err)) {
      pushLog(err);
      return;
    }
    const std::vector<BoardNote> beforeStack =
        game_->boardColumns(staged_)[column];
    staged_ = std::move(trial);
    columnCursor_ = column;
    tipDirty_ = true;
    BoardColumns merged = game_->boardColumns(staged_);
    const std::vector<BoardNote>& stack = merged[column];

    // Judge the touch immediately, poker-style: did this crystal make a
    // hand, grow a hand, do nothing, or curdle? The verdict pops under the
    // Rack so the player never has to wonder whether that was right.
    {
      auto columnMatch = [](const std::vector<BoardNote>& s)
          -> std::optional<VerticalMatch> {
        if (s.empty()) return std::nullopt;
        BoardColumns one(1, s);
        return analyzeBoard(one).vertical[0];
      };
      auto before = columnMatch(beforeStack);
      auto after = columnMatch(stack);
      const int newIdx = static_cast<int>(stack.size()) - 1;
      std::vector<int> sIdx = after ? after->scoringIdx : std::vector<int>{};
      auto clash = clashFlags(stack, sIdx);
      const NoteCard& card = game_->blind.hand[handIdx];
      const std::string sock = "socket " + std::to_string(column + 1);
      if (newIdx < static_cast<int>(clash.size()) && clash[newIdx]) {
        setPop("✕ " + crystalShort(card.midi()) + " SMEARS in " + sock +
                   " - touching colors curdle, and it costs Points",
               pairAttr(kPairWarning, A_BOLD));
      } else if (after && std::find(sIdx.begin(), sIdx.end(), newIdx) !=
                              sIdx.end()) {
        const int level =
            game_->run.patternLevels[static_cast<int>(after->type)];
        const long long pts = patternPointsAtLevel(after->type, level);
        if (!before) {
          setPop(patternDisplayName(after->type, after->rootPc) + "  " +
                     std::to_string(pts) + " pts",
                 pairAttr(kPairScoring, A_BOLD));
        } else if (after->type != before->type) {
          const long long beforePts = patternPointsAtLevel(
              before->type,
              game_->run.patternLevels[static_cast<int>(before->type)]);
          std::string ptsText =
              pts > beforePts ? std::to_string(beforePts) + " → " +
                                    std::to_string(pts) + " pts"
                              : std::to_string(pts) + " pts";
          setPop(rankLabel(before->type) + " → " +
                     patternDisplayName(after->type, after->rootPc) + "  " +
                     ptsText,
                 pairAttr(kPairScoring, A_BOLD));
        } else {
          setPop("+ " + crystalShort(card.midi()) + " doubles into the " +
                     rankLabel(after->type),
                 pairAttr(kPairScoring, A_BOLD));
        }
      } else {
        setPop("✕ " + crystalShort(card.midi()) + " adds nothing in " +
                   sock + " - no recipe here uses it yet",
               pairAttr(kPairWarning, A_BOLD));
      }
      // A bigger hand can still be the wrong move: if this touch un-matched
      // a filled Order step, the Order bonus (and its Mult) just walked out.
      const auto& map = game_->blind.songMap;
      const int sub = std::max(1, game_->run.boardConfig.subdivisions);
      if (!map.empty() && column % sub == 0) {
        const int slot = (column / sub) % static_cast<int>(map.size());
        auto matchesOrder = [&](const std::optional<VerticalMatch>& m) {
          return m && m->rootPc == map[slot].rootPc &&
                 chordQuality(m->type) == chordQuality(map[slot].type);
        };
        if (matchesOrder(before) && !matchesOrder(after)) {
          setPop("✕ breaks the Order: " + sock + " wanted " +
                     patternDisplayName(map[slot].type, map[slot].rootPc),
                 pairAttr(kPairWarning, A_BOLD));
        } else if (!matchesOrder(before) && matchesOrder(after)) {
          BoardAnalysis fullA = analyzeBoard(merged);
          int done = 0;
          for (size_t i2 = 0; i2 < map.size(); ++i2) {
            const int col2 = static_cast<int>(i2) * sub;
            if (col2 < static_cast<int>(fullA.vertical.size()) &&
                fullA.vertical[col2] &&
                fullA.vertical[col2]->rootPc == map[i2].rootPc &&
                chordQuality(fullA.vertical[col2]->type) ==
                    chordQuality(map[i2].type))
              ++done;
          }
          int firstOpen = -1;
          for (size_t i2 = 0; i2 < map.size(); ++i2) {
            const int col2 = static_cast<int>(i2) * sub;
            const bool ok =
                col2 < static_cast<int>(fullA.vertical.size()) &&
                fullA.vertical[col2] &&
                fullA.vertical[col2]->rootPc == map[i2].rootPc &&
                chordQuality(fullA.vertical[col2]->type) ==
                    chordQuality(map[i2].type);
            if (!ok && firstOpen < 0) firstOpen = col2;
          }
          // Keep it moving: a finished step hops the cursor to the next
          // open socket immediately.
          if (firstOpen >= 0) columnCursor_ = firstOpen;
          if (done == static_cast<int>(map.size()))
            setPopRainbow("◆  O R D E R   C O M P L E T E  ◆");
        }
      }
      const bool wasGreen =
          tutorialNeedsCard(game_->blind.hand[handIdx]) ||
          std::find(assistHint_.progressionCards.begin(),
                    assistHint_.progressionCards.end(), handIdx) !=
              assistHint_.progressionCards.end();
      if (wasGreen) hopToNextGreen(handIdx);
    }

    // Hear what you just built: the whole beat when it holds a chord, the
    // lone note otherwise.
    std::set<int> pcs;
    for (const auto& n : stack) pcs.insert(n.pitchClass);
    if (pcs.size() >= 3 || stack.size() >= 3) {
      std::vector<int> midis;
      for (const auto& n : stack) midis.push_back(n.midi);
      audio_.play(AudioEngine::synthesizeStack(midis, 0.6));
    } else {
      playNoteSound(game_->blind.hand[handIdx].midi());
    }
  }

  // Flow: hop the hand cursor to the next stageable green crystal, so
  // Space-Space-Space walks a whole recipe without arrowing around.
  void hopToNextGreen(int from) {
    auto isGreen = [&](int i) {
      const NoteCard& c = game_->blind.hand[i];
      if (tutorialNeedsCard(c)) return true;
      return std::find(assistHint_.progressionCards.begin(),
                       assistHint_.progressionCards.end(), i) !=
             assistHint_.progressionCards.end();
    };
    auto order = orderedHandIndices();
    if (order.empty()) return;
    auto it = std::find(order.begin(), order.end(), from);
    size_t start = it == order.end() ? 0 : static_cast<size_t>(it - order.begin());
    for (size_t k = 1; k <= order.size(); ++k) {
      int cand = order[(start + k) % order.size()];
      const NoteCard& c = game_->blind.hand[cand];
      const int maxUses =
          c.effect && *c.effect == NoteEffectType::Echo ? 2 : 1;
      if (isGreen(cand) && stagedCount(cand) < maxUses) {
        handCursor_ = cand;
        return;
      }
    }
  }

  void toggleStage(int handIdx) {
    const auto& blind = game_->blind;
    if (handIdx < 0 || handIdx >= static_cast<int>(blind.hand.size())) return;
    const NoteCard& card = blind.hand[handIdx];
    bool echo = card.effect && *card.effect == NoteEffectType::Echo;
    int count = stagedCount(handIdx);
    int maxUses = echo ? 2 : 1;
    if (count >= maxUses) {
      staged_.erase(std::remove_if(staged_.begin(), staged_.end(),
                                   [&](const Placement& p) {
                                     return p.handIndex == handIdx;
                                   }),
                    staged_.end());
      tipDirty_ = true;
      return;
    }
    stageAt(handIdx, columnCursor_);
  }

  // The always-on coaching line: the single most useful next step.
  std::string computeTip() {
    const auto& blind = game_->blind;
    if (tutorial_) return tutorialTipText();
    // Harsh clashes come first: they actively cost Points.
    {
      BoardColumns merged = game_->boardColumns(staged_);
      BoardAnalysis analysis = analyzeBoard(merged);
      for (size_t t = 0; t < merged.size(); ++t) {
        std::vector<int> sIdx;
        if (analysis.vertical[t]) sIdx = analysis.vertical[t]->scoringIdx;
        auto clash = clashFlags(merged[t], sIdx);
        for (size_t i = 0; i < clash.size(); ++i) {
          if (!clash[i]) continue;
          return "TIP: socket " + std::to_string(t + 1) + " has a curdling " +
                 crystalName(merged[t][i].midi) +
                 " - it LOSES Points. Move it or build around it.";
        }
      }
    }
    if (!staged_.empty())
      return "Place (P) commits your " + std::to_string(staged_.size()) +
             " staged crystal(s) - or keep adding, up to " +
             std::to_string(blind.maxPlacements()) + " per Turn.";
    if (!blind.songMap.empty() &&
        orderStepsDone() == static_cast<int>(blind.songMap.size()))
      return "ORDER ✓ bonus banked - the Rack is yours now.";
    if (assistHint_.familiarProgression)
      {
        const std::string what =
            patternDisplayName(assistHint_.progressionType,
                               assistHint_.progressionRoot);
        const std::string where =
            "socket " + std::to_string(assistHint_.progressionColumn + 1);
        std::string need;
        for (int pc : assistHint_.progressionMissingPcs)
          need += (need.empty() ? "" : ", ") + colorName(pc);
        if (assistHint_.progressionCards.empty() && !need.empty())
          return "No Order crystals in this tray - spares can be "
                 "Discarded, and anything strong still scores.";
        if (!need.empty())
          return "Order booster: " + what + " in " + where +
                 " - missing " + need + ".";
        return "Order booster: " + what + " in " + where + ".";
      }
    BoardColumns merged = game_->boardColumns();
    // A socket one crystal away from a Trio is the clearest possible move.
    for (size_t t = 0; t < merged.size(); ++t) {
      int missing, root;
      PatternType type;
      if (!triadCompletion(merged[t], &missing, &type, &root)) continue;
      bool holding = false;
      for (const auto& card : blind.hand)
        if (card.pitchClass == missing) holding = true;
      return "TIP: socket " + std::to_string(t + 1) + " is one " +
             colorName(missing) + " away from " + colorName(root) + " " +
             patternName(type) +
             (holding ? " - you're holding one!" : " - find one!");
    }
    const Game::BoardHint& hint = assistHint_;
    if (hint.handNotes >= 4)
      return "TIP: " + withArticle(patternName(hint.handType)) +
             " hides in your tray. Press ? for clues, or hover crystals for "
             "recipes.";
    if (hint.chordUpgrade)
      return "TIP: socket " + std::to_string(hint.upgradeColumn + 1) + "'s " +
             patternName(hint.upgradeFrom) + " could grow into " +
             withArticle(patternName(hint.upgradeTo)) +
             " with one right crystal.";
    if (hint.melodyExtend)
      return "TIP: one crystal near socket " +
             std::to_string(hint.melodyColumn + 1) +
             " would extend your crest line.";
    bool anyPlaced = false;
    for (const auto& c : blind.board) anyPlaced = anyPlaced || !c.empty();
    if (!anyPlaced)
      return "TIP: stack 3 crystals that share a recipe in ONE socket "
             "(hover crystals to see recipes).";
    return "TIP: lay stepping crystals across sockets for a Stairway - or "
           "Ignite (Enter) when ready.";
  }

  void unstageNote(const NoteHit& hit) {
    for (auto it = staged_.rbegin(); it != staged_.rend(); ++it) {
      if (it->column != hit.column) continue;
      if (game_->blind.hand[it->handIndex].midi() != hit.midi) continue;
      staged_.erase(std::next(it).base());
      tipDirty_ = true;
      clearPop();
      return;
    }
  }

  std::vector<std::vector<int>> boardMidis(bool withStaged) const {
    BoardColumns cols =
        withStaged ? game_->boardColumns(staged_) : game_->boardColumns();
    std::vector<std::vector<int>> midis(cols.size());
    for (size_t t = 0; t < cols.size(); ++t)
      for (const auto& n : cols[t]) midis[t].push_back(n.midi);
    return midis;
  }

  // Board audio with real held notes: a sustained card renders once, ringing
  // across its tail beats instead of retriggering.
  std::vector<std::vector<AudioEngine::SeqNote>> boardSpans(
      bool withStaged) const {
    BoardColumns cols =
        withStaged ? game_->boardColumns(staged_) : game_->boardColumns();
    std::vector<std::vector<AudioEngine::SeqNote>> spans(cols.size());
    for (size_t t = 0; t < cols.size(); ++t) {
      for (const auto& n : cols[t]) {
        if (n.sustainTail) continue;  // rendered by its source note's span
        int span = 1;
        for (size_t k = t + 1; k < cols.size(); ++k) {
          bool found = false;
          for (const auto& m : cols[k])
            if (m.sustainTail && m.cardId == n.cardId) found = true;
          if (!found) break;
          ++span;
        }
        spans[t].push_back({n.midi, span});
      }
    }
    return spans;
  }

  std::string planMovesText(const BoardPlan& plan) const {
    if (plan.placements.empty()) return "hold";
    std::string moves;
    for (const auto& p : plan.placements) {
      if (p.handIndex < 0 ||
          p.handIndex >= static_cast<int>(game_->blind.hand.size()))
        continue;
      if (!moves.empty()) moves += " ";
      moves += crystalShort(game_->blind.hand[p.handIndex].midi()) + "@" +
               std::to_string(p.column + 1);
    }
    return moves.empty() ? "hold" : moves;
  }

  // Cache key for the solver: it recomputes only when the Board, Hand, or
  // staged placements actually change.
  std::string plannerInputKey() const {
    std::string key;
    key.reserve(160);
    for (const auto& column : game_->blind.board) {
      key += "|";
      for (const auto& card : column) key += std::to_string(card.id) + ",";
    }
    key += "/";
    for (const auto& card : game_->blind.hand)
      key += std::to_string(card.id) + ",";
    key += "/";
    for (const auto& placement : staged_)
      key += std::to_string(placement.handIndex) + ":" +
             std::to_string(placement.column) + ",";
    return key;
  }

  void stageBestTurnPlan() {
    if (assistPlans_.empty()) {
      pushLog("TURN SOLVER: no legal placement from this Hand.");
      return;
    }
    std::string err;
    if (!game_->validatePlacements(assistPlans_[0].placements, &err)) {
      pushLog("TURN SOLVER could not stage its plan: " + err);
      return;
    }
    staged_ = assistPlans_[0].placements;
    if (!staged_.empty()) {
      handCursor_ = staged_.back().handIndex;
      columnCursor_ = staged_.back().column;
    }
    tipDirty_ = true;
    pushLog("TURN SOLVER staged #1: " + planMovesText(assistPlans_[0]) +
            ". " + assistPlans_[0].summary + ".");
  }

  // The single scoring event of the Blind.
  BlindOutcome doPerform() {
    walkStep_ = -1;  // performing ends the walkthrough
    const auto performedMidis = boardMidis(false);
    audio_.play(AudioEngine::synthesizeBoardSpans(
        boardSpans(false), bpm_, game_->run.boardConfig.subdivisions,
        tutorial_));
    PerformResult result = game_->performBlind();
    Recording take;
    take.title = "Firing " + std::to_string(recordings_.size() + 1) + ": " +
                 (tutorial_ ? "Tutorial" : std::string(blindName(game_->blind.type)));
    take.mapName = game_->blind.songMapName + " - " +
                   songMapText(game_->blind.songMap);
    take.midis = performedMidis;
    take.score = result.breakdown.total;
    take.bpm = bpm_;
    take.subdivisions = game_->run.boardConfig.subdivisions;
    recordings_.push_back(std::move(take));
    pushLog("Saved to the Gallery. Press B to replay this piece anytime.");
    pushLog("--- IGNITE ---");
    for (const auto& event : result.breakdown.events) {
      pushLog(event.label);
      drawBlindScreen();
      napms(90);
    }
    for (const auto& expl : result.firstTimeExplanations)
      pushLog("NEW PATTERN - " + expl);
    drawBlindScreen();
    napms(400);
    // A little fanfare: rising for a clear, falling for a miss.
    if (result.cleared)
      audio_.play(AudioEngine::synthesizeMelody({72, 76, 79, 84}, 0.11));
    else
      audio_.play(AudioEngine::synthesizeMelody({55, 51, 48}, 0.2));
    return result.cleared ? BlindOutcome::Cleared : BlindOutcome::Failed;
  }

  // Handles a mouse event on the blind screen. Returns a key to feed the
  // regular key handler, or 0 when fully handled here.
  // Finds the staged_ index behind a staged board note hit.
  int stagedIndexFor(const NoteHit& hit) const {
    for (int i = static_cast<int>(staged_.size()) - 1; i >= 0; --i) {
      if (staged_[i].column != hit.column) continue;
      if (game_->blind.hand[staged_[i].handIndex].midi() != hit.midi) continue;
      return i;
    }
    return -1;
  }

  int handleBlindMouse(const MEVENT& ev) {
    const bool press = ev.bstate & BUTTON1_PRESSED;
    const bool release =
        ev.bstate & (BUTTON1_RELEASED | BUTTON1_CLICKED);
    if (!press && !release) {
      // Motion: track hover and drag.
      if (dragCard_ >= 0 || dragPlacement_ >= 0 || dragCommitted_)
        dragMoved_ = true;
      updateHover(ev.x, ev.y);
      return 0;
    }
    if (press) {
      mouseX_ = ev.x;
      mouseY_ = ev.y;
      for (const auto& hand : handRects_) {
        if (hand.r.contains(ev.x, ev.y)) {
          handCursor_ = hand.handIndex;
          dragCard_ = hand.handIndex;
          dragMoved_ = false;
          playNoteSound(game_->blind.hand[hand.handIndex].midi());
          return 0;
        }
      }
      // Pressing a staged board note picks it up for a move between beats;
      // committed notes are locked in for the Blind.
      for (const auto& n : noteHits_) {
        if (!n.r.contains(ev.x, ev.y)) continue;
        if (n.staged) {
          dragPlacement_ = stagedIndexFor(n);
          dragMoved_ = false;
          if (dragPlacement_ >= 0) playNoteSound(n.midi);
        } else {
          dragCommitted_ = true;
          dragMoved_ = false;
        }
        return 0;
      }
      return 0;
    }
    // Release / click.
    mouseX_ = ev.x;
    mouseY_ = ev.y;
    const int card = dragCard_;
    const int placement = dragPlacement_;
    const bool committed = dragCommitted_;
    const bool moved = dragMoved_;
    dragCard_ = -1;
    dragPlacement_ = -1;
    dragCommitted_ = false;
    dragMoved_ = false;

    for (const auto& b : blindButtons_)
      if (b.r.contains(ev.x, ev.y)) return b.key;

    int colHit = -1;
    for (size_t t = 0; t < columnRects_.size(); ++t)
      if (columnRects_[t].contains(ev.x, ev.y)) colHit = static_cast<int>(t);

    // A staged note being dragged: move it to another beat, or off the
    // Board to take it back into the hand. A plain click also takes it back.
    if (placement >= 0 && placement < static_cast<int>(staged_.size())) {
      if (moved && colHit >= 0 && colHit != staged_[placement].column) {
        std::vector<Placement> trial = staged_;
        trial[placement].column = colHit;
        std::string err;
        if (game_->validatePlacements(trial, &err)) {
          staged_ = std::move(trial);
          columnCursor_ = colHit;
          tipDirty_ = true;
          playNoteSound(
              game_->blind.hand[staged_[placement].handIndex].midi());
        } else {
          pushLog(err);
        }
      } else if (moved && colHit < 0) {
        staged_.erase(staged_.begin() + placement);
        tipDirty_ = true;
        clearPop();
      } else if (!moved) {
        staged_.erase(staged_.begin() + placement);
        tipDirty_ = true;
        clearPop();
      }
      return 0;
    }
    if (committed && moved) {
      pushLog("Placed crystals are locked in for the Blind - only staged "
              "(yellow) crystals can be dragged.");
      return 0;
    }

    // Click (no drag) on a hand card: raise/lower it in the multi-select.
    if (card >= 0 && !moved) {
      if (raised_.count(card)) raised_.erase(card);
      else raised_.insert(card);
      return 0;
    }
    // Drop a dragged hand card onto a socket - a raised card brings the
    // whole raised set with it, in tray order.
    if (card >= 0 && moved && colHit >= 0) {
      if (raised_.count(card)) {
        for (int idx : orderedHandIndices())
          if (raised_.count(idx)) stageAt(idx, colHit);
        raised_.clear();
      } else {
        stageAt(card, colHit);
      }
      return 0;
    }
    // Click a staged note (terminals without press events): take it back.
    for (const auto& n : noteHits_) {
      if (n.staged && n.r.contains(ev.x, ev.y)) {
        unstageNote(n);
        return 0;
      }
    }
    // Click a beat: select it and HEAR its chord; double-click: place the
    // selected card there.
    if (colHit >= 0) {
      auto now = Clock::now();
      bool dbl = colHit == lastClickColumn_ &&
                 now - lastClickTime_ < std::chrono::milliseconds(400);
      lastClickColumn_ = colHit;
      lastClickTime_ = now;
      if (dbl) {
        stageAt(handCursor_, colHit);
      } else {
        columnCursor_ = colHit;
        playColumnSound(colHit);
      }
      return 0;
    }
    return 0;
  }

  void showPatternGuide() {
    // The Blend Book: Left/Right rotates every recipe around the wheel.
    // Rotating a shape never changes what it makes - that IS the lesson.
    static int root = 0;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar("BLEND BOOK - recipe collection");
        mvaddstr(2, 2,
                 "Stack crystals in ONE socket; it scores its ONE strongest "
                 "Blend (no subsets, sizes never change identity).");
        attron(A_BOLD);
        mvaddstr(3, 2,
                 "THE LADDER: SPARK 5 < PAIR 5 < TWINS/RING/MIRROR 10 < "
                 "TRIO 15 < QUAD 20 < QUINT 25 < HEX 30 < SEPT 35");
        attroff(A_BOLD);
        // The wheel itself, painted. A recipe is a SHAPE on this wheel;
        // Left/Right slides the shape around without changing it.
        {
          int wx = 2;
          attron(A_BOLD);
          mvaddstr(4, wx, "WHEEL: ");
          attroff(A_BOLD);
          wx += 7;
          int rootX = wx, rootW = 3;
          for (int pos = 0; pos < 12; ++pos) {
            int pc = wheelPc(pos);
            std::string name = colorName(pc);
            if (pc == root) {
              rootX = wx;
              rootW = static_cast<int>(name.size());
            }
            attron(colorAttr(pc) | A_BOLD | (pc == root ? A_REVERSE : 0));
            mvaddstr(4, wx, name.c_str());
            attroff(colorAttr(pc) | A_BOLD | (pc == root ? A_REVERSE : 0));
            wx += static_cast<int>(name.size()) + 1;
          }
          attron(pairAttr(kPairDisabled, A_DIM));
          mvaddstr(4, wx + 1,
                   "touching colors smear · spaced colors ring · ♪ the "
                   "chromatic scale");
          attroff(pairAttr(kPairDisabled, A_DIM));
          (void)rootX;
          (void)rootW;
        }
        attron(A_BOLD);
        std::string rootLine = "RECIPES FROM BASE " + colorName(root) +
                               "   < Left/Right turns the wheel >";
        mvaddstr(5, 2, rootLine.c_str());
        mvaddstr(6, 2,
                 fit("BLEND", 17).append("LV PTS  MULT RECIPE").c_str());
        attroff(A_BOLD);
        struct GuideRow {
          PatternType type;
          const char* fixedExample;  // nullptr = use the chord recipe
        };
        const GuideRow rows[] = {
            {PatternType::Single, "one lone crystal in a socket"},
            {PatternType::Interval, "any two different colors stacked"},
            {PatternType::Unison, "the exact same crystal twice"},
            {PatternType::PerfectFifth, nullptr},
            {PatternType::Octave, "same color, different sizes"},
            {PatternType::MajorTriad, nullptr},
            {PatternType::MinorTriad, nullptr},
            {PatternType::DiminishedTriad, nullptr},
            {PatternType::AugmentedTriad, nullptr},
            {PatternType::Sus2Triad, nullptr},
            {PatternType::Sus4Triad, nullptr},
            {PatternType::MajorSixth, nullptr},
            {PatternType::DominantSeventh, nullptr},
            {PatternType::MajorSeventh, nullptr},
            {PatternType::MinorSeventh, nullptr},
            {PatternType::DominantNinth, nullptr},
            {PatternType::DominantEleventh, nullptr},
            {PatternType::DominantThirteenth, nullptr},
            {PatternType::MajorArpeggio, nullptr},
            {PatternType::MinorArpeggio, nullptr},
            {PatternType::ScaleRun, "3+ stepping crests, one direction"},
        };
        int row = 7;
        for (const auto& g : rows) {
          int level = game_ ? game_->run.patternLevels[static_cast<int>(g.type)]
                            : 1;
          std::string example;
          if (g.fixedExample) {
            example = g.fixedExample;
          } else if (g.type == PatternType::PerfectFifth) {
            example = colorName(root) + " + " +
                      colorName((root + 7) % 12) + " (rings from across)";
          } else if (g.type == PatternType::MajorArpeggio) {
            example = colorRecipe(PatternType::MajorTriad, root) +
                      " across sockets (crest)";
          } else if (g.type == PatternType::MinorArpeggio) {
            example = colorRecipe(PatternType::MinorTriad, root) +
                      " across sockets (crest)";
          } else {
            example = colorRecipe(g.type, root) + " stacked in one socket";
          }
          bool seen = game_ && game_->run.seenPatterns.count(g.type) > 0;
          char buf[64];
          std::snprintf(buf, sizeof(buf), "%-17s%-3d%-5lld%-5lld",
                        patternName(g.type).c_str(), level,
                        patternPointsAtLevel(g.type, level),
                        patternMultAtLevel(g.type, level));
          if (seen) attron(pairAttr(kPairScoring, A_BOLD));
          mvaddstr(row, 2, seen ? "◆" : " ");
          mvaddstr(row, 4, buf);
          if (seen) attroff(pairAttr(kPairScoring, A_BOLD));
          drawColorWords(row, 4 + 30, example);
          ++row;
        }
        mvaddstr(row++, 2,
                 "More families exist (Shade/Tense/Frail/Twist Quads, "
                 "Bright/Dusk Quints, Hexes, Septs).");
        mvaddstr(row++, 2,
                 "GREEN NEXT follows the Order. AMBER EXTRA only improves "
                 "the selected socket; save it until the Order is done.");
        drawButtons(LINES - 1,
                    {{"Hue Wheel (W)", 'w'}, {"Back", '\n'}}, &guideButtons_,
                    true, "Left/Right: turn the wheel");
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(guideButtons_);
      if (ch == KEY_LEFT) root = (root + 11) % 12;
      else if (ch == KEY_RIGHT) root = (root + 1) % 12;
      else if (ch == 'w' || ch == 'W') screenHueWheel();
      else if (ch != KEY_RESIZE) return;
    }
  }
  std::vector<ButtonHit> guideButtons_;

  // The HUE WHEEL: the game's combination lab. A recipe is a shape on the
  // wheel; the center swatch shows the ACTUAL hue those Colors mix into.
  // Up/Down browses blend families, Left/Right turns the base one spoke.
  void screenHueWheel() {
    static int base = 0;
    static int famIdx = 1;  // start on the Bright Trio
    const std::vector<PatternType> fams = {
        PatternType::PerfectFifth,      PatternType::MajorTriad,
        PatternType::MinorTriad,        PatternType::Sus2Triad,
        PatternType::Sus4Triad,         PatternType::DiminishedTriad,
        PatternType::AugmentedTriad,    PatternType::MajorSixth,
        PatternType::DominantSeventh,   PatternType::MajorSeventh,
        PatternType::MinorSeventh,      PatternType::DominantNinth,
        PatternType::DominantEleventh,  PatternType::DominantThirteenth,
    };
    constexpr double kPi = 3.14159265358979323846;
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar("HUE WHEEL - how colors combine");
        const PatternType ft = fams[famIdx];
        std::vector<int> pcs;
        if (ft == PatternType::PerfectFifth) {
          pcs = {base, (base + 7) % 12};
        } else {
          for (const auto& f : chordFamilies()) {
            if (f.type != ft) continue;
            for (int off : f.offsets) pcs.push_back((base + off) % 12);
          }
        }
        std::set<int> members(pcs.begin(), pcs.end());

        // The ring, with the recipe's members lit up.
        const int cx = COLS / 2, cy = 10;
        const double rx = 24.0, ry = 6.0;
        for (int pos = 0; pos < 12; ++pos) {
          int pc = wheelPc(pos);
          double a = pos * kPi / 6.0;
          int x = cx + static_cast<int>(std::lround(rx * std::sin(a)));
          int y = cy - static_cast<int>(std::lround(ry * std::cos(a)));
          std::string label = pc == base ? "[" + colorName(pc) + "]"
                                         : colorName(pc);
          x -= static_cast<int>(label.size()) / 2;
          int attr = colorAttr(pc) | A_BOLD |
                     (members.count(pc) ? A_REVERSE : 0);
          attron(attr);
          mvaddstr(y, x, label.c_str());
          attroff(attr);
        }

        // The center swatch: the recipe's real mixed hue.
        {
          int attr = glowAttrFor(pcs);
          std::string bar =
              glowBar(12, static_cast<int>(members.size()));
          attron(attr);
          mvaddstr(cy - 1, cx - 6, bar.c_str());
          mvaddstr(cy, cx - 6, bar.c_str());
          attroff(attr);
        }

        int row = cy + 8;
        double strength = 0.0;
        mixHue(pcs, &strength);
        {
          std::string title =
              "BLEND: " + pretty(patternDisplayName(
                              ft, ft == PatternType::PerfectFifth ? -1
                                                                  : base));
          std::string aka =
              " ♪ " + pretty(musicalName(
                          ft, ft == PatternType::PerfectFifth ? -1 : base));
          int tx = (COLS - static_cast<int>(displayWidth(title) +
                                            displayWidth(aka))) /
                   2;
          attron(A_BOLD);
          mvaddstr(row, tx, title.c_str());
          attroff(A_BOLD);
          attron(pairAttr(kPairDisabled, A_DIM));
          mvaddstr(row, tx + static_cast<int>(displayWidth(title)),
                   aka.c_str());
          attroff(pairAttr(kPairDisabled, A_DIM));
          ++row;
        }
        {
          std::string recipe;
          for (int pc : pcs) recipe += colorName(pc) + " ";
          std::string line = "RECIPE: " + recipe;
          int x = (COLS - static_cast<int>(displayWidth(line))) / 2;
          mvaddstr(row, x, "RECIPE: ");
          drawColorWords(row, x + 8, recipe);
          ++row;
        }
        {
          std::string feel = strength > 0.6
                                 ? "a tight shape: it mixes vivid"
                                 : strength > 0.3
                                       ? "a spread shape: it mixes soft"
                                       : "a torn shape: it mixes murky";
          std::string line = "MIX: " + feel +
                             (members.size() >= 4
                                  ? "  ·  dots mark 4+ color blends"
                                  : "");
          attron(pairAttr(kPairInstrument, A_BOLD));
          mvaddstr(row, (COLS - static_cast<int>(displayWidth(line))) / 2,
                   line.c_str());
          attroff(pairAttr(kPairInstrument, A_BOLD));
          ++row;
          std::string aka =
              "♪ the wheel is the chromatic scale - vivid mixes are "
              "consonant, murky ones dissonant";
          attron(pairAttr(kPairDisabled, A_DIM));
          mvaddstr(row, (COLS - static_cast<int>(displayWidth(aka))) / 2,
                   aka.c_str());
          attroff(pairAttr(kPairDisabled, A_DIM));
          ++row;
        }

        // This Blind's Order rendered as the sequence of light it will
        // become on the Rack.
        if (game_ && !game_->blind.songMap.empty()) {
          std::string head = "THIS BLIND'S ORDER, AS LIGHT:";
          mvaddstr(row, (COLS - static_cast<int>(head.size())) / 2,
                   head.c_str());
          ++row;
          const size_t steps = game_->blind.songMap.size();
          const int swatchW = 10;
          int total = static_cast<int>(steps) * swatchW +
                      (static_cast<int>(steps) - 1) * 5;
          int x = (COLS - total) / 2;
          for (size_t i = 0; i < steps; ++i) {
            const SongMapStep& step = game_->blind.songMap[i];
            std::vector<int> spcs;
            for (const auto& f : chordFamilies()) {
              if (f.type != step.type) continue;
              for (int off : f.offsets)
                spcs.push_back((step.rootPc + off) % 12);
            }
            int attr = glowAttrFor(spcs);
            attron(attr);
            mvaddstr(row, x,
                     glowBar(swatchW,
                             static_cast<int>(spcs.size())).c_str());
            attroff(attr);
            std::string nm = colorName(step.rootPc);
            mvaddstr(row + 1, x + (swatchW - static_cast<int>(nm.size())) / 2,
                     nm.c_str());
            if (i + 1 < steps) mvaddstr(row, x + swatchW + 1, "→");
            x += swatchW + 5;
          }
          row += 2;
        }

        drawButtons(LINES - 1, {{"Back", '\n'}}, &buttons, true,
                    "Left/Right: turn the base · Up/Down: change blend");
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons);
      if (ch == KEY_LEFT) base = wheelPc((wheelPos(base) + 11) % 12);
      else if (ch == KEY_RIGHT) base = wheelPc((wheelPos(base) + 1) % 12);
      else if (ch == KEY_UP)
        famIdx = (famIdx + static_cast<int>(fams.size()) - 1) %
                 static_cast<int>(fams.size());
      else if (ch == KEY_DOWN)
        famIdx = (famIdx + 1) % static_cast<int>(fams.size());
      else if (ch != KEY_RESIZE)
        return;
    }
  }

  bool confirmQuit(BlindOutcome* outcome) {
    std::vector<Rect> items;
    int selected = 0;
    const char* labels[3] = {"Resume (R)", "Abandon run, main menu (M)",
                             "Quit CHROMA (Q)"};
    const int keys[3] = {'r', 'm', 'q'};
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar("PAUSED");
        mvaddstr(LINES / 3, (COLS - 18) / 2, "The run is paused.");
        items.clear();
        for (int i = 0; i < 3; ++i) {
          int y = LINES / 3 + 3 + i * 2;
          int x = (COLS - 34) / 2;
          if (i == selected) attron(pairAttr(kPairSelected, A_REVERSE));
          mvaddstr(y, x, fit(std::string("  ") + labels[i], 34).c_str());
          if (i == selected) attroff(pairAttr(kPairSelected, A_REVERSE));
          items.push_back({x, y, 34, 1});
        }
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey({}, items, &selected, '\n');
      if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) ch = keys[selected];
      if (ch == KEY_UP) selected = (selected + 2) % 3;
      else if (ch == KEY_DOWN) selected = (selected + 1) % 3;
      else if (ch == 'r' || ch == 'R' || ch == 27) return false;
      else if (ch == 'm') {
        *outcome = BlindOutcome::ToMenu;
        return true;
      } else if (ch == 'q' || ch == 'Q') {
        *outcome = BlindOutcome::QuitApp;
        return true;
      }
    }
  }

  BlindOutcome playBlind() {
    resetBlindUiState();
    while (true) {
      if (tooSmall()) {
        readKey();
        continue;
      }
      tutorialUpdate();
      checkWalk();
      drawBlindScreen();
      int ch = readKey();
      const bool walkTour =
          walkStep_ >= 0 && walkSteps()[walkStep_].cond == kWalkNone;
      if (ch == KEY_MOUSE) {
        MEVENT ev;
        if (getmouse(&ev) != OK) continue;
        if (walkTour) {
          if (ev.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) advanceWalk();
          continue;
        }
        ch = handleBlindMouse(ev);
        if (ch == 0) continue;
      }
      // Tour steps: any key moves the walkthrough along (Q still pauses).
      if (walkTour && ch != KEY_RESIZE && ch != 'q' && ch != 'Q') {
        advanceWalk();
        continue;
      }
      const int ncols = static_cast<int>(game_->blind.board.size());
      switch (ch) {
        case KEY_RESIZE:
          break;
        case KEY_LEFT:
          moveHand(-1);
          break;
        case KEY_RIGHT:
          moveHand(1);
          break;
        case '\t':
          hopToNextGreen(handCursor_);
          break;
        case '-':
        case '_':
          changeTempo(-2);
          break;
        case '=':
        case '+':
          changeTempo(2);
          break;
        case '[':
          if (columnCursor_ > 0) --columnCursor_;
          break;
        case ']':
          if (columnCursor_ + 1 < ncols) ++columnCursor_;
          break;
        case ' ':
          toggleStage(handCursor_);
          break;
        case 'u':
        case 'U':
        case KEY_BACKSPACE:
        case 127:
        case 8:
          if (!staged_.empty()) {
            staged_.pop_back();
            tipDirty_ = true;
            clearPop();
          }
          break;
        case 'c':
        case 'C':
          staged_.clear();
          tipDirty_ = true;
          clearPop();
          break;
        case 'v':
        case 'V': {
          walkVPressed_ = true;
          auto spans = boardSpans(true);
          bool any = false;
          for (const auto& c : spans) any = any || !c.empty();
          if (any)
            audio_.play(AudioEngine::synthesizeBoardSpans(
                spans, bpm_, game_->run.boardConfig.subdivisions, tutorial_));
          else
            pushLog("The Rack is empty; nothing to test.");
          break;
        }
        case 'm':
        case 'M':
          audio_.toggleMute();
          break;
        case 'b':
        case 'B':
          screenSongbook();
          break;
        case 'l':
        case 'L':
          showLog_ = !showLog_;
          break;
        case 'a':
        case 'A':
          stageBestTurnPlan();
          break;
        case '?': {
          for (size_t i = 0; i < assistPlans_.size(); ++i) {
            const auto& plan = assistPlans_[i];
            pushLog("TURN BRANCH #" + std::to_string(i + 1) + ": " +
                    planMovesText(plan) + " -> " + plan.summary +
                    " = " + std::to_string(plan.breakdown.total) +
                    " (" + (plan.scoreGain >= 0 ? "+" : "") +
                    std::to_string(plan.scoreGain) + ").");
          }
          // Teaching hints explain why the branches work.
          Game::BoardHint hint = game_->boardHints(staged_);
          if (hint.familiarProgression) {
            pushLog("Order hint (" + game_->blind.songMapName +
                    "): next, build " +
                    patternDisplayName(hint.progressionType,
                                       hint.progressionRoot) +
                    " in socket " +
                    std::to_string(hint.progressionColumn + 1) + ": " +
                    colorRecipe(hint.progressionType,
                                hint.progressionRoot) + ".");
            if (!hint.progressionMissingPcs.empty()) {
              std::string missing = "Missing from tray: ";
              for (size_t i = 0; i < hint.progressionMissingPcs.size(); ++i) {
                if (i) missing += ", ";
                missing += colorName(hint.progressionMissingPcs[i]);
              }
              pushLog(missing +
                      ". Place any NEXT crystals you have, then draw.");
            }
          } else if (hint.handNotes >= 3) {
            if (hintLevel_ == 0) {
              pushLog("Hint: " + withArticle(patternName(hint.handType)) +
                      " (" + std::to_string(hint.handNotes) +
                      " crystals) is hiding in your tray. Find its colors; "
                      "ask again for more.");
            } else if (hintLevel_ == 1) {
              pushLog("Hint: that " + patternName(hint.handType) +
                      " is based on " + colorName(hint.handRoot) +
                      ". Which colors does it need?");
            } else {
              pushLog("Hint: " + colorName(hint.handRoot) + " " +
                      patternName(hint.handType) + " = " +
                      colorRecipe(hint.handType, hint.handRoot) +
                      " - any sizes work. Find those crystals.");
            }
            hintLevel_ = std::min(hintLevel_ + 1, 2);
          } else {
            pushLog("Hint: no big Blend hides in this tray. Think crest "
                    "lines across sockets, or Discard.");
          }
          if (hint.chordUpgrade)
            pushLog("Hint: socket " +
                    std::to_string(hint.upgradeColumn + 1) + "'s " +
                    patternName(hint.upgradeFrom) + " could grow into " +
                    withArticle(patternName(hint.upgradeTo)) +
                    " with one right crystal.");
          if (hint.melodyExtend)
            pushLog("Hint: one well-placed crystal around socket " +
                    std::to_string(hint.melodyColumn + 1) +
                    " would strengthen your crest line.");
          break;
        }
        case 'h':
        case 'H':
          showPatternGuide();
          break;
        case 'w':
        case 'W':
          screenHueWheel();
          break;
        case 'p':
        case 'P': {
          if (tutorial_ && tutorialStep_ < tutorialStepsTotal() &&
              !tutorialChordReady_) {
            pushLog("GUIDED ANTE: finish the green blend before placing it.");
            break;
          }
          std::string err;
          if (!game_->validatePlacements(staged_, &err)) {
            pushLog(err);
            break;
          }
          std::string placed = "Placed";
          for (const auto& p : staged_)
            placed += " " +
                      crystalShort(game_->blind.hand[p.handIndex].midi()) +
                      "@" + std::to_string(p.column + 1);
          game_->commitHand(staged_);
          staged_.clear();
          raised_.clear();
          tipDirty_ = true;
          hintLevel_ = 0;
          handCursor_ = std::min(
              handCursor_,
              std::max(0, static_cast<int>(game_->blind.hand.size()) - 1));
          pushLog(placed + ".  Turns left: " +
                  std::to_string(game_->blind.turnsLeft) + ".");
          if (game_->blind.turnsLeft == 0) {
            pushLog("No Turns remain. Igniting the Rack...");
            drawBlindScreen();
            napms(500);
            return doPerform();
          }
          break;
        }
        case 'd':
        case 'D': {
          if (staged_.empty() && raised_.empty()) {
            pushLog("Select crystals first: click them (◉), or stage 1-5 "
                    "with Space - then Discard replaces them.");
            break;
          }
          if (game_->blind.discardsLeft <= 0) {
            pushLog("No Discards left.");
            break;
          }
          if (raised_.size() > 5) {
            pushLog("At most 5 crystals per Discard.");
            break;
          }
          std::vector<int> unique;
          if (!raised_.empty())
            unique.assign(raised_.begin(), raised_.end());
          else
            for (const auto& p : staged_) unique.push_back(p.handIndex);
          std::sort(unique.begin(), unique.end());
          unique.erase(std::unique(unique.begin(), unique.end()),
                       unique.end());
          std::string names;
          for (int i : unique)
            names += crystalShort(game_->blind.hand[i].midi()) + " ";
          game_->performDiscard(unique);
          staged_.clear();
          raised_.clear();
          tipDirty_ = true;
          hintLevel_ = 0;
          handCursor_ = std::min(
              handCursor_,
              std::max(0, static_cast<int>(game_->blind.hand.size()) - 1));
          pushLog("Discarded " + names + "(" +
                  std::to_string(game_->blind.discardsLeft) +
                  " Discards left).");
          break;
        }
        case '\n':
        case '\r':
        case KEY_ENTER: {
          if (tutorial_ && tutorialStep_ < tutorialStepsTotal()) {
            pushLog("GUIDED ANTE: finish and PLACE all four Order sockets "
                    "first.");
            break;
          }
          if (!staged_.empty()) {
            pushLog("You have staged crystals: Place commits them, C clears "
                    "them.");
            break;
          }
          bool anyPlaced = false;
          for (const auto& c : game_->blind.board)
            anyPlaced = anyPlaced || !c.empty();
          if (!anyPlaced) {
            pushLog("The Rack is empty. Place crystals before igniting.");
            break;
          }
          const bool clearlyDone =
              !game_->blind.songMap.empty() &&
              orderStepsDone() ==
                  static_cast<int>(game_->blind.songMap.size()) &&
              lastProjected_.total >= game_->blind.target;
          if (game_->blind.turnsLeft > 0 && !clearlyDone &&
              !confirm("Ignite now? " +
                       std::to_string(game_->blind.turnsLeft) +
                       " unused Turn(s) pay $1 each."))
            break;
          return doPerform();
        }
        case 'q':
        case 'Q': {
          BlindOutcome outcome;
          if (confirmQuit(&outcome)) return outcome;
          break;
        }
        default: {
          if (ch >= '1' && ch <= '9' && ch - '1' < ncols)
            columnCursor_ = ch - '1';
          break;
        }
      }
    }
  }

  // --- Blind result --------------------------------------------------------

  void startResultLoop() {
    audio_.playLoop(AudioEngine::synthesizeLoopSpans(
        boardSpans(false), drumsOn_, bpm_,
        game_->run.boardConfig.subdivisions, tutorial_));
  }

  void screenBlindResult() {
    const auto& blind = game_->blind;
    int reward = blindReward(blind.type);
    int unused = blind.turnsLeft;
    game_->grantBlindReward();
    // The victory loop: your Rack fires on repeat with a groove underneath.
    startResultLoop();
    // Recap what the piece contained.
    BoardColumns finalCols = game_->boardColumns();
    BoardAnalysis finalBa = analyzeBoard(finalCols);
    std::string chords = "Blends: ";
    std::string melody = "Flows: ";
    {
      bool anyC = false, anyH = false;
      for (const auto& v : finalBa.vertical) {
        if (!v) continue;
        chords += pretty(patternDisplayName(v->type, v->rootPc)) + " · ";
        anyC = true;
      }
      for (const auto& h : finalBa.horizontal) {
        melody += pretty(patternDisplayName(h.type, h.rootPc)) + " · ";
        anyH = true;
      }
      if (!anyC) chords += "none";
      if (!anyH) melody += "none";
    }
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar(headerText());
        int row = LINES / 5;
        std::string banner =
            tutorial_ ? (game_->blind.type == BlindType::Boss
                              ? "★  GUIDED ANTE COMPLETE  ★"
                              : "★  GUIDED ANTE " +
                                    std::to_string(tutorialBlindIndex_ + 1) +
                                    "/3 CLEARED  ★")
                      : "★  " + std::string(blindName(blind.type)) +
                            " CLEARED  ★";
        drawRainbowText(row,
                        (COLS - static_cast<int>(displayWidth(banner))) / 2,
                        banner);
        char buf[120];
        std::snprintf(buf, sizeof(buf),
                      "%lld PTS × %lld MULT = %lld  /  Target %lld",
                      blind.result.points, blind.result.mult, blind.score,
                      blind.target);
        mvaddstr(row + 2, (COLS - 50) / 2, buf);

        // THE PIECE, as a solid banner of light: one segment per socket -
        // hue from its Colors, saturation from how solidly they agree, the
        // hand rank printed on the bar, and the shapes that ran across the
        // bars drawn beneath.
        {
          const int n = static_cast<int>(finalCols.size());
          const int segW =
              clampInt((COLS - 8) / std::max(1, n) - 1, 4, 16);
          const int bw = n * (segW + 1) - 1;
          const int bx = std::max(2, (COLS - bw) / 2);
          for (int t = 0; t < n; ++t) {
            int x = bx + t * (segW + 1);
            if (finalCols[t].empty()) {
              std::string gap;
              for (int i = 0; i < segW; ++i) gap += "·";
              attron(pairAttr(kPairDisabled, A_DIM));
              mvaddstr(row + 4, x, gap.c_str());
              mvaddstr(row + 5, x, gap.c_str());
              attroff(pairAttr(kPairDisabled, A_DIM));
              continue;
            }
            std::vector<int> pcs;
            std::set<int> uniq;
            for (const auto& note : finalCols[t]) {
              pcs.push_back(note.pitchClass);
              uniq.insert(note.pitchClass);
            }
            std::string label;
            if (finalBa.vertical[t]) {
              const auto& v = *finalBa.vertical[t];
              const int level =
                  game_->run.patternLevels[static_cast<int>(v.type)];
              label = rankLabel(v.type) + " " +
                      std::to_string(patternPointsAtLevel(v.type, level));
            } else {
              for (const auto& h : finalBa.horizontal)
                if (h.startColumn <= t && t <= h.endColumn)
                  label = rankLabel(h.type);
            }
            int attr = glowAttrFor(pcs);
            attron(attr);
            mvaddstr(row + 4, x,
                     glowBar(segW, static_cast<int>(uniq.size())).c_str());
            mvaddstr(row + 5, x,
                     glowBar(segW, static_cast<int>(uniq.size()), label)
                         .c_str());
            attroff(attr);
          }
          // The flow shapes across the bars: each Cascade or Stairway is a
          // labeled rail under the sockets it crossed.
          for (const auto& h : finalBa.horizontal) {
            int x1 = bx + h.startColumn * (segW + 1);
            int x2 = bx + h.endColumn * (segW + 1) + segW;
            std::string rail;
            for (int i = 0; i < x2 - x1; ++i) rail += "━";
            attron(pairAttr(kPairInstrument, A_BOLD));
            mvaddstr(row + 6, x1, rail.c_str());
            std::string tag = " " + rankLabel(h.type) + " ";
            mvaddstr(row + 6,
                     x1 + (x2 - x1 - static_cast<int>(tag.size())) / 2,
                     tag.c_str());
            attroff(pairAttr(kPairInstrument, A_BOLD));
          }
        }

        {
          int cx = (COLS - static_cast<int>(displayWidth(chords))) / 2;
          mvaddstr(row + 8, cx, fit(chords, COLS - 8).c_str());
          drawColorWords(row + 8, cx, chords);
          int mx = (COLS - static_cast<int>(displayWidth(melody))) / 2;
          mvaddstr(row + 9, mx, fit(melody, COLS - 8).c_str());
          drawColorWords(row + 9, mx, melody);
        }
        std::snprintf(buf, sizeof(buf),
                      "Reward: $%d + $%d unused Turns   ·   Money: $%d",
                      reward, unused, game_->run.money);
        mvaddstr(row + 11, (COLS - 52) / 2, buf);
        std::string jam = std::string("◆ Your piece is looping") +
                          (drumsOn_ ? " with the workshop groove ◆"
                                    : " (groove off) ◆");
        attron(pairAttr(kPairInstrument, A_BOLD));
        mvaddstr(row + 12, (COLS - static_cast<int>(displayWidth(jam))) / 2,
                 jam.c_str());
        attroff(pairAttr(kPairInstrument, A_BOLD));
        drawButtons(LINES - 2,
                    {{drumsOn_ ? "Groove off (D)" : "Groove on (D)", 'd'},
                     {"Restart loop (R)", 'r'},
                     {"Continue", '\n'}},
                    &buttons, true);
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons);
      if (ch == 'r' || ch == 'R') {
        startResultLoop();
      } else if (ch == 'd' || ch == 'D') {
        drumsOn_ = !drumsOn_;
        startResultLoop();
      } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
        audio_.stop();
        return;
      }
    }
  }

  // --- Audition ------------------------------------------------------------

  void screenAudition() {
    game_->generateAudition();
    auto& aud = game_->audition;
    audio_.play(AudioEngine::synthesizeAudition(aud.targetMidi));
    std::vector<ButtonHit> buttons;
    std::vector<Rect> choiceRects;
    int chosen = -1;  // audition the candidates before locking one in
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar(tutorial_ ? "GUIDED ANTE - EARN A CRYSTAL"
                                : "CALIBRATION - tune the bench by ear");
        int row = LINES / 5;
        attron(A_BOLD);
        {
          std::string ref = "◆ Reference: the bench's tuning crystal, " +
                            crystalName(69) + " ◆";
          mvaddstr(row, (COLS - static_cast<int>(displayWidth(ref))) / 2,
                   ref.c_str());
        }
        attroff(A_BOLD);
        mvaddstr(row + 2, (COLS - 62) / 2,
                 "The mystery crystal is ONE of these four. Hear each "
                 "candidate (1-4),");
        mvaddstr(row + 3, (COLS - 62) / 2,
                 "replay the mystery (P) to compare, then lock your answer "
                 "in (Enter).");
        choiceRects.clear();
        for (int i = 0; i < 4; ++i) {
          int y = row + 5 + i;
          int x = (COLS - 24) / 2;
          std::string line = std::to_string(i + 1) + ")  " +
                             crystalShort(aud.choiceMidis[i]) + "  " +
                             crystalName(aud.choiceMidis[i]);
          bool isCorrect = i == aud.correctIndex;
          int attr = aud.answered && isCorrect
                         ? pairAttr(kPairScoring, A_BOLD)
                         : colorAttrForMidi(aud.choiceMidis[i]) |
                               (i == chosen ? A_REVERSE : 0);
          attron(attr);
          mvaddstr(y, x, fit(line, 24).c_str());
          attroff(attr);
          choiceRects.push_back({x, y, 24, 1});
        }
        buttons.clear();
        if (aud.answered) {
          std::string reveal =
              "The crystal was " + crystalName(aud.targetMidi) + ".";
          mvaddstr(row + 10, (COLS - 40) / 2, reveal.c_str());
          if (aud.correct) {
            attron(pairAttr(kPairScoring, A_BOLD));
            mvaddstr(row + 11, (COLS - 40) / 2,
                     ("Correct! " + crystalName(aud.targetMidi) +
                      " was added to your Deck.")
                         .c_str());
            attroff(pairAttr(kPairScoring, A_BOLD));
          } else {
            attron(pairAttr(kPairWarning, A_BOLD));
            mvaddstr(row + 11, (COLS - 40) / 2,
                     "Not this time. No new crystal.");
            attroff(pairAttr(kPairWarning, A_BOLD));
          }
          drawButtons(LINES - 1, {{"Continue", '\n'}}, &buttons, true);
        } else {
          char label[48];
          std::snprintf(label, sizeof(label), "Mystery again (%d) (P)",
                        aud.replaysLeft);
          drawButtons(LINES - 1,
                      {{label, 'p'},
                       {"Full compare (R)", 'r'},
                       {"Lock in (Enter)", '\n'}},
                      &buttons, true,
                      "1-4 hears a candidate · same again locks it in");
        }
        wnoutrefresh(stdscr);
        doupdate();
      }
      int clicked = -1;
      int ch = waitKey(buttons, aud.answered ? std::vector<Rect>{} : choiceRects,
                       &clicked, -2);
      if (ch == -2 && clicked >= 0) ch = '1' + clicked;
      if (!aud.answered) {
        if (ch >= '1' && ch <= '4') {
          const int pick = ch - '1';
          if (pick == chosen) {
            // Same candidate twice = lock it in.
            game_->answerAudition(pick);
            if (aud.correct)
              audio_.play(
                  AudioEngine::synthesizeStack({aud.targetMidi}, 0.5));
          } else {
            // Audition the candidate: hear it, compare, decide.
            chosen = pick;
            audio_.play(AudioEngine::synthesizeStack(
                {aud.choiceMidis[pick]}, 0.6));
          }
        } else if ((ch == '\n' || ch == '\r' || ch == KEY_ENTER) &&
                   chosen >= 0) {
          game_->answerAudition(chosen);
          if (aud.correct)
            audio_.play(AudioEngine::synthesizeStack({aud.targetMidi}, 0.5));
        } else if ((ch == 'p' || ch == 'P') && aud.replaysLeft > 0) {
          aud.replaysLeft -= 1;
          audio_.play(AudioEngine::synthesizeStack({aud.targetMidi}, 0.8));
        } else if (ch == 'r' || ch == 'R') {
          audio_.play(AudioEngine::synthesizeAudition(aud.targetMidi));
        }
      } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
        return;
      }
    }
  }

  // --- Shop ----------------------------------------------------------------

  std::string offerTitle(const ShopOffer& offer) {
    switch (offer.kind) {
      case ShopOffer::Kind::Instrument:
        return instrumentDefinition(offer.instrument).name;
      case ShopOffer::Kind::PatternUpgrade: {
        int level =
            game_->run.patternLevels[static_cast<int>(offer.pattern)];
        return patternName(offer.pattern) + " LV " + std::to_string(level) +
               " -> LV " + std::to_string(level + 1);
      }
      case ShopOffer::Kind::NoteEffectService:
        return std::string("Charm: ") +
               noteEffectDefinition(offer.effect).name;
      case ShopOffer::Kind::NoteCard:
        return "Crystal: " + crystalName(offer.noteCard.midi());
      case ShopOffer::Kind::NoteTuning:
        return "Polish a Crystal (+" + std::to_string(kNoteTuningBonus) + ")";
      case ShopOffer::Kind::BoardUpgrade:
        return std::string("Rack: ") +
               boardUpgradeDefinition(offer.boardUpgrade).name;
    }
    return "";
  }

  std::string offerDescription(const ShopOffer& offer) {
    switch (offer.kind) {
      case ShopOffer::Kind::Instrument:
        return instrumentDefinition(offer.instrument).description;
      case ShopOffer::Kind::PatternUpgrade:
        return "Raises this Pattern's Points and Mult immediately.";
      case ShopOffer::Kind::NoteEffectService:
        return std::string(noteEffectDefinition(offer.effect).description) +
               " Applies to one crystal of your choice.";
      case ShopOffer::Kind::NoteCard: {
        const int pc = offer.noteCard.pitchClass;
        std::string desc =
            "Adds this exact crystal to your Deck permanently.";
        if (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10)
          desc += " " + colorName(pc) +
                  " completes recipes your starter colors can't, like " +
                  colorRecipe(PatternType::MajorTriad, (pc + 8) % 12) + ".";
        return desc;
      }
      case ShopOffer::Kind::NoteTuning:
        return "A crystal of your choice permanently earns +" +
               std::to_string(kNoteTuningBonus) +
               " Points whenever it scores. The upgrade that makes one "
               "crystal shine.";
      case ShopOffer::Kind::BoardUpgrade:
        return boardUpgradeDefinition(offer.boardUpgrade).description;
    }
    return "";
  }

  // Returns the chosen card id, or -1 on cancel.
  // mode 0: effect-free cards. 1: any card. 2: effect-free plus cards
  // already holding Sustain (they upgrade to Whole Note).
  int screenDeckBrowser(const std::string& title, const std::string& blurb,
                        int mode) {
    std::vector<const NoteCard*> cards;
    if (mode == 1) {
      for (const auto& c : game_->run.deck) cards.push_back(&c);
    } else {
      for (const auto& c : game_->run.deck)
        if (!c.effect ||
            (mode == 2 && *c.effect == NoteEffectType::Sustain))
          cards.push_back(&c);
    }
    if (cards.empty()) return -1;
    std::sort(cards.begin(), cards.end(),
              [](const NoteCard* a, const NoteCard* b) {
                if (a->midi() != b->midi()) return a->midi() < b->midi();
                return a->id < b->id;
              });
    int selected = 0;
    std::vector<Rect> cardRects;
    std::vector<ButtonHit> buttons;
    const int perRow = 7;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar(title);
        mvaddstr(2, 3, pretty(blurb).c_str());
        cardRects.clear();
        const int gridW = perRow * 13;
        const int gx = std::max(2, (COLS - gridW) / 2);
        for (size_t i = 0; i < cards.size(); ++i) {
          int r = 4 + static_cast<int>(i) / perRow;
          int c = gx + (static_cast<int>(i) % perRow) * 13;
          bool sel = static_cast<int>(i) == selected;
          if (sel) attron(pairAttr(kPairSelected, A_REVERSE));
          mvaddstr(r, c,
                   fit("[" + cardLabel(*cards[i]) + "]", 12).c_str());
          if (sel) attroff(pairAttr(kPairSelected, A_REVERSE));
          cardRects.push_back({c, r, 12, 1});
        }
        drawButtons(LINES - 1, {{"Apply (Enter)", '\n'}, {"Cancel (C)", 'c'}},
                    &buttons, true);
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons, cardRects, &selected, -3);
      if (ch == -3) {
        auto now = Clock::now();
        if (selected == shopClickIdx_ &&
            now - shopClickTime_ < std::chrono::milliseconds(450)) {
          ch = '\n';  // double-click applies to this crystal
        } else {
          shopClickIdx_ = selected;
          shopClickTime_ = now;
          continue;
        }
      }
      int n = static_cast<int>(cards.size());
      if (ch == KEY_LEFT && selected > 0) --selected;
      else if (ch == KEY_RIGHT && selected + 1 < n) ++selected;
      else if (ch == KEY_UP && selected - perRow >= 0) selected -= perRow;
      else if (ch == KEY_DOWN && selected + perRow < n) selected += perRow;
      else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER)
        return cards[selected]->id;
      else if (ch == 'c' || ch == 'C' || ch == 27)
        return -1;
    }
  }

  // Returns the slot to replace (0-4), or -1 on cancel.
  int screenInstrumentReplace(InstrumentType incoming) {
    int selected = 0;
    std::vector<Rect> rows;
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar("MODULE SLOTS FULL");
        mvaddstr(3, 4,
                 (std::string("Replace which Module with ") +
                  instrumentDefinition(incoming).name + "?")
                     .c_str());
        rows.clear();
        for (int i = 0; i < kInstrumentSlots; ++i) {
          const auto& def = instrumentDefinition(game_->run.instruments[i]);
          std::string line = std::to_string(i + 1) + ") " +
                             std::string(def.name) + " - " + def.description;
          int y = 5 + i * 2;
          if (i == selected) attron(pairAttr(kPairSelected, A_REVERSE));
          mvaddstr(y, 4, fit(line, COLS - 8).c_str());
          if (i == selected) attroff(pairAttr(kPairSelected, A_REVERSE));
          rows.push_back({4, y, COLS - 8, 1});
        }
        drawButtons(LINES - 1,
                    {{"Replace (Enter)", '\n'}, {"Cancel (C)", 'c'}},
                    &buttons, true);
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons, rows, &selected, 0);
      if (ch == KEY_UP && selected > 0) --selected;
      else if (ch == KEY_DOWN && selected + 1 < kInstrumentSlots) ++selected;
      else if (ch >= '1' && ch <= '5') return ch - '1';
      else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) return selected;
      else if (ch == 'c' || ch == 'C' || ch == 27) return -1;
    }
  }

  void screenShop() {
    int selected = 0;
    const bool bossNext = game_->run.blindType == BlindType::Big;
    const long long nextBossTarget = blindTarget(game_->run.ante, BlindType::Boss);
    const int nextBossLoops = songLoopsNeeded(nextBossTarget);
    std::string message = tutorial_
                              ? (bossNext
                                     ? "GUIDED ANTE: a Boss is next. Your four-blend Order is enough; the store is where later runs get stronger."
                                     : "GUIDED ANTE: clears earn money. This store sells permanent changes for later Blinds; browse, buy, or Leave.")
                              : bossNext
                              ? "NEXT IS A BOSS: fill the Order " +
                                    std::to_string(nextBossLoops) +
                                    (nextBossLoops == 1 ? " time. " : " times. ") +
                                    (nextBossLoops > game_->run.boardConfig.measures
                                         ? "Buy Extra Sockets now."
                                         : "Your Rack is long enough.")
                              : "Welcome. Fill the Order first, then spend for the next Blind.";
    std::vector<Rect> offerRects;
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        erase();
        auto& shop = game_->shop;
        const int n = static_cast<int>(shop.offers.size());
        selected = std::min(selected, n - 1);
        char head[96];
        std::snprintf(head, sizeof(head), "SHOP | $%d | Reroll $%d",
                      game_->run.money, shop.rerollCost);
        drawHeaderBar(head);
        offerRects.clear();
        const int margin = std::max(2, COLS / 30);
        // Once the permanent Extra Measure shelf and the special upgrade are
        // both present, a single row would make them unreadable. Four wide
        // columns keep each offer intelligible even at 100 characters.
        const int perRow = n > 5 ? 4 : n;
        const int offerRows = (n + perRow - 1) / perRow;
        const int colW = (COLS - 2 * margin) / perRow;
        for (int i = 0; i < n; ++i) {
          const ShopOffer& offer = shop.offers[i];
          int x = margin + (i % perRow) * colW;
          int baseRow = 3 + (i / perRow) * 11;
          bool sel = i == selected;
          if (sel) attron(pairAttr(kPairSelected, A_REVERSE));
          mvaddstr(baseRow, x,
                   fit(pretty(offerTitle(offer)), colW - 3).c_str());
          if (sel) attroff(pairAttr(kPairSelected, A_REVERSE));
          if (offer.sold) {
            attron(pairAttr(kPairDisabled, A_DIM));
            mvaddstr(baseRow + 1, x, "SOLD");
            attroff(pairAttr(kPairDisabled, A_DIM));
          } else {
            char cost[16];
            std::snprintf(cost, sizeof(cost), "$%d", offer.cost);
            mvaddstr(baseRow + 1, x, cost);
          }
          int row = baseRow + 3;
          for (const auto& l :
               wrapText(offerDescription(offer),
                        static_cast<size_t>(colW - 4)))
            if (row < baseRow + 9) mvaddstr(row++, x, pretty(l).c_str());
          offerRects.push_back({x, baseRow, colW - 3, 9});
        }
        const int footerRow = 3 + offerRows * 11;
        // The full inventory, always visible: every Module with its effect,
        // the Deck's exact composition by Color and size, and the Rack.
        {
          auto effectShort = [](InstrumentType t) -> const char* {
            switch (t) {
              case InstrumentType::Piano: return "+4 Mult bright/dusk";
              case InstrumentType::Harp: return "+4 Mult flows";
              case InstrumentType::UprightBass: return "+10 deepest";
              case InstrumentType::Organ: return "x2 Mult on 6+";
              case InstrumentType::Minimalist: return "+8 Mult on 1-2";
              case InstrumentType::Octaver: return "+5 per double";
              case InstrumentType::GrandPiano: return "+6 Mult wide";
              case InstrumentType::Looper: return "first panel again";
              default: return "";
            }
          };
          int frow = footerRow;
          int x = margin;
          attron(A_BOLD);
          mvaddstr(frow, x, "MODULES ");
          attroff(A_BOLD);
          x += 8;
          if (game_->run.instruments.empty()) {
            attron(pairAttr(kPairDisabled, A_DIM));
            mvaddstr(frow, x, "none yet - they bend the scoring rules");
            attroff(pairAttr(kPairDisabled, A_DIM));
          }
          for (size_t i = 0; i < game_->run.instruments.size(); ++i) {
            const auto& def =
                instrumentDefinition(game_->run.instruments[i]);
            std::string chunk = std::string(def.name) + " (" +
                                effectShort(game_->run.instruments[i]) +
                                ")  ";
            if (x + static_cast<int>(chunk.size()) > COLS - margin &&
                frow < LINES - 4) {
              ++frow;
              x = margin + 8;
            }
            attron(pairAttr(kPairInstrument, A_BOLD));
            mvaddstr(frow, x, def.name);
            attroff(pairAttr(kPairInstrument, A_BOLD));
            x += static_cast<int>(std::string(def.name).size());
            attron(pairAttr(kPairDisabled, A_DIM));
            mvaddstr(frow, x,
                     (" (" + std::string(effectShort(
                                 game_->run.instruments[i])) + ")  ")
                         .c_str());
            attroff(pairAttr(kPairDisabled, A_DIM));
            x += static_cast<int>(std::string(effectShort(
                                      game_->run.instruments[i]))
                                      .size()) +
                 5;
          }
          ++frow;
          // Deck composition: every Color count in its hue, sizes after.
          x = margin;
          attron(A_BOLD);
          mvaddstr(frow, x,
                   ("DECK " + std::to_string(game_->run.deck.size()) + " ")
                       .c_str());
          attroff(A_BOLD);
          x += 6 + static_cast<int>(
                       std::to_string(game_->run.deck.size()).size());
          std::map<int, int> byColor;
          std::map<int, int> byOctave;
          for (const auto& c : game_->run.deck) {
            byColor[c.pitchClass]++;
            byOctave[c.octave]++;
          }
          for (int pos = 0; pos < 12; ++pos) {
            const int pc = wheelPc(pos);
            if (!byColor.count(pc)) continue;
            std::string chunk =
                colorName(pc) + "×" + std::to_string(byColor[pc]) + " ";
            if (x + static_cast<int>(chunk.size()) >= COLS - margin) break;
            attron(colorAttr(pc));
            mvaddstr(frow, x, chunk.c_str());
            attroff(colorAttr(pc));
            x += static_cast<int>(displayWidth(chunk));
          }
          {
            std::string sizes = " · ";
            for (auto it = byOctave.begin(); it != byOctave.end(); ++it)
              sizes += sizeName(it->first) + "×" +
                       std::to_string(it->second) + " ";
            sizes += "· Rack " +
                     std::to_string(game_->run.boardConfig.positions()) +
                     " sockets";
            attron(pairAttr(kPairDisabled, A_DIM));
            mvaddstr(frow, x,
                     fit(sizes, std::max(0, COLS - margin - x)).c_str());
            attroff(pairAttr(kPairDisabled, A_DIM));
          }
        }
        mvaddstr(LINES - 2, margin,
                 fit(message, COLS - 2 * margin).c_str());
        drawButtons(LINES - 1,
                    {{"Buy (Enter)", '\n'},
                     {"Reroll (R)", 'r'},
                     {"Leave (L)", 'l'}},
                    &buttons, true, "click an offer to select it");
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons, offerRects, &selected, -3);
      if (ch == -3) {
        // A click selects; a second click on the same offer within the
        // double-click window buys it.
        auto now = Clock::now();
        if (selected == shopClickIdx_ &&
            now - shopClickTime_ < std::chrono::milliseconds(450)) {
          ch = '\n';
        } else {
          shopClickIdx_ = selected;
          shopClickTime_ = now;
          continue;
        }
      }
      auto& shop = game_->shop;
      const int n = static_cast<int>(shop.offers.size());
      if (ch == KEY_LEFT && selected > 0) --selected;
      else if (ch == KEY_RIGHT && selected + 1 < n) ++selected;
      else if (ch == 'l' || ch == 'L') return;
      else if (ch == 'r' || ch == 'R') {
        if (game_->canAfford(shop.rerollCost)) {
          game_->rerollShop();
          message = "Offers rerolled.";
        } else {
          message = "Not enough money to reroll.";
        }
      } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
        ShopOffer& offer = shop.offers[selected];
        if (offer.sold) {
          message = "Already sold.";
          continue;
        }
        if (offer.kind == ShopOffer::Kind::BoardUpgrade &&
            offer.boardUpgrade == BoardUpgradeType::ExtraBeat &&
            game_->run.boardConfig.measures >= kMaxMeasures) {
          message = "The Rack is at its 4-panel / 16-socket maximum.";
          continue;
        }
        if (!game_->canAfford(offer.cost)) {
          message = "Not enough money.";
          continue;
        }
        switch (offer.kind) {
          case ShopOffer::Kind::Instrument: {
            int slot = -1;
            if (static_cast<int>(game_->run.instruments.size()) >=
                kInstrumentSlots) {
              slot = screenInstrumentReplace(offer.instrument);
              if (slot < 0) {
                message = "Replacement cancelled.";
                continue;
              }
            }
            game_->buyInstrument(selected, slot);
            message = std::string("Bought ") +
                      instrumentDefinition(offer.instrument).name + ".";
            break;
          }
          case ShopOffer::Kind::PatternUpgrade: {
            game_->buyPatternUpgrade(selected);
            message = "Upgraded " + patternName(offer.pattern) + " to LV " +
                      std::to_string(game_->run.patternLevels[static_cast<int>(
                          offer.pattern)]) +
                      ".";
            break;
          }
          case ShopOffer::Kind::NoteEffectService: {
            const bool sustainOffer =
                offer.effect == NoteEffectType::Sustain;
            int cardId = screenDeckBrowser(
                std::string("DECK - choose a crystal for ") +
                    noteEffectDefinition(offer.effect).name,
                std::string(noteEffectDefinition(offer.effect).description) +
                    (sustainOffer ? " (LNG crystals upgrade to Pillar.)"
                                  : ""),
                sustainOffer ? 2 : 0);
            if (cardId < 0) {
              message = "No crystal chosen.";
              continue;
            }
            game_->buyNoteEffect(selected, cardId);
            message = std::string("Applied ") +
                      noteEffectDefinition(offer.effect).name + ".";
            break;
          }
          case ShopOffer::Kind::NoteTuning: {
            int cardId = screenDeckBrowser(
                "DECK - polish a crystal",
                "The chosen crystal permanently gains +" +
                    std::to_string(kNoteTuningBonus) +
                    " base Points whenever it scores. Stacks across shops.",
                1);
            if (cardId < 0) {
              message = "No crystal chosen.";
              continue;
            }
            game_->buyNoteTuning(selected, cardId);
            message = "Polished a crystal: +" +
                      std::to_string(kNoteTuningBonus) + " Points.";
            break;
          }
          case ShopOffer::Kind::NoteCard: {
            game_->buyNoteCard(selected);
            audio_.play(
                AudioEngine::synthesizeStack({offer.noteCard.midi()}, 0.5));
            message = "Added " + crystalName(offer.noteCard.midi()) +
                      " to your Deck.";
            break;
          }
          case ShopOffer::Kind::BoardUpgrade: {
            game_->buyBoardUpgrade(selected);
            message = std::string("Bought ") +
                      boardUpgradeDefinition(offer.boardUpgrade).name +
                      ". Takes effect next Blind.";
            break;
          }
        }
      }
    }
  }

  // --- Run summary ---------------------------------------------------------

  void screenRunSummary(bool victory) {
    std::vector<ButtonHit> buttons;
    while (true) {
      if (!tooSmall()) {
        erase();
        drawHeaderBar(victory ? "VICTORY" : "RUN OVER");
        int row = LINES / 4;
        attron(victory ? pairAttr(kPairScoring, A_BOLD)
                       : pairAttr(kPairWarning, A_BOLD));
        {
          std::string banner = victory
                                   ? "★ ★ ★  You conquered all three Antes!  ★ ★ ★"
                                   : "✖  The Blind goes unbeaten. Run over.  ✖";
          int bx = (COLS - static_cast<int>(displayWidth(banner))) / 2;
          if (victory) {
            drawRainbowRule(row - 2, bx - 4,
                            static_cast<int>(displayWidth(banner)) + 8);
            drawRainbowText(row, bx, banner);
            drawRainbowRule(row + 2, bx - 4,
                            static_cast<int>(displayWidth(banner)) + 8);
          } else {
            mvaddstr(row, bx, banner.c_str());
          }
        }
        attroff(victory ? pairAttr(kPairScoring, A_BOLD)
                        : pairAttr(kPairWarning, A_BOLD));
        char buf[120];
        std::snprintf(buf, sizeof(buf), "Reached: Ante %d, %s",
                      game_->run.ante, blindName(game_->blind.type));
        mvaddstr(row + 2, (COLS - 34) / 2, buf);
        std::snprintf(buf, sizeof(buf), "Final Ignite: %lld / target %lld",
                      game_->blind.score, game_->blind.target);
        mvaddstr(row + 3, (COLS - 34) / 2, buf);
        std::snprintf(buf, sizeof(buf), "Money: $%d   Deck: %d crystals",
                      game_->run.money,
                      static_cast<int>(game_->run.deck.size()));
        mvaddstr(row + 4, (COLS - 34) / 2, buf);
        std::snprintf(buf, sizeof(buf), "Seed: %llu",
                      static_cast<unsigned long long>(runSeed_));
        attron(A_BOLD);
        mvaddstr(row + 6, (COLS - 34) / 2, buf);
        attroff(A_BOLD);
        drawButtons(row + 9, {{"Main Menu", '\n'}}, &buttons, true);
        wnoutrefresh(stdscr);
        doupdate();
      }
      int ch = waitKey(buttons);
      if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) return;
    }
  }
};

}  // namespace

int runApp(const AppOptions& opts) {
  App app(opts);
  return app.run();
}

}  // namespace notehand

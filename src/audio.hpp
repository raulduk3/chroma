#pragma once

// audio: procedural waveform generation and playback through miniaudio.

#include <memory>
#include <vector>

#include "music.hpp"

namespace notehand {

class AudioEngine {
 public:
  AudioEngine();
  ~AudioEngine();
  AudioEngine(const AudioEngine&) = delete;
  AudioEngine& operator=(const AudioEngine&) = delete;

  // Returns false when no audio device is available; the game stays playable.
  bool init();
  void shutdown();

  bool available() const;
  void setMuted(bool muted);
  bool muted() const;
  void toggleMute() { setMuted(!muted()); }

  // A sequenced note with a duration in board positions (held notes ring
  // across several beats instead of retriggering).
  struct SeqNote {
    int midi = 0;
    int span = 1;
  };

  // Replaces whatever is currently playing.
  void play(std::vector<float> samples);
  // Politely waits its turn: appends after whatever is currently playing
  // (jingles and confirmations must never cut off the note being heard).
  void queue(std::vector<float> samples);
  // Like play, but repeats seamlessly until replaced or stopped.
  void playLoop(std::vector<float> samples);
  void stop();

  // --- Pure synthesis helpers (48 kHz mono sine with attack/release) ---
  // One stacked chord (or single note) sounding together.
  static std::vector<float> synthesizeStack(const std::vector<int>& midis,
                                            double seconds = 0.7);
  // A quick sequential melody (UI feedback, jingles).
  static std::vector<float> synthesizeMelody(const std::vector<int>& midis,
                                             double perNote = 0.14);
  // The Board, left to right: each time position sounds its stack; empty
  // positions are rests. columnMidis[t] holds the MIDI numbers at position t.
  // `bpm` and `subdivisions` make the board behave like a real sequencer.
  // Leave bpm at 0 for the compact legacy preview.
  static std::vector<float> synthesizeBoard(
      const std::vector<std::vector<int>>& columnMidis, double bpm = 0.0,
      int subdivisions = 1, bool strum = false);
  // The Board with an optional laid-back drum loop under it, sized for
  // seamless looping. `strum` gives chord stacks a small guitar-like rake.
  static std::vector<float> synthesizeLoop(
      const std::vector<std::vector<int>>& columnMidis, bool withDrums,
      double bpm = 78.0, int subdivisions = 1, bool strum = false);
  // Span-aware variants: held notes render as one long envelope.
  static std::vector<float> synthesizeBoardSpans(
      const std::vector<std::vector<SeqNote>>& columns, double bpm = 0.0,
      int subdivisions = 1, bool strum = false);
  static std::vector<float> synthesizeLoopSpans(
      const std::vector<std::vector<SeqNote>>& columns, bool withDrums,
      double bpm = 78.0, int subdivisions = 1, bool strum = false);
  // Reference A4, a pause, then the hidden target note.
  static std::vector<float> synthesizeAudition(int targetMidi);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace notehand

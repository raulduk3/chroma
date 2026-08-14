#include "audio.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#include "miniaudio.h"

namespace notehand {

namespace {

constexpr int kSampleRate = 48000;
constexpr double kPi = 3.14159265358979323846;
constexpr double kAttackSeconds = 0.005;
constexpr double kReleaseSeconds = 0.04;
constexpr float kGain = 0.42f;

// Renders one note into buffer[start..start+frames): a warm pluck rather
// than a bare sine - fundamental plus two decaying overtones under a gentle
// exponential envelope. amplitude already includes chord normalization.
void renderNote(std::vector<float>& buffer, size_t start, size_t frames,
                int midi, float amplitude, double decay = 2.4) {
  const double freq = midiToFrequency(midi);
  const double w = 2.0 * kPi * freq;
  const size_t attack =
      std::min(frames / 2, static_cast<size_t>(kAttackSeconds * kSampleRate));
  const size_t release =
      std::min(frames / 2, static_cast<size_t>(kReleaseSeconds * kSampleRate));
  for (size_t i = 0; i < frames; ++i) {
    double t = static_cast<double>(i) / kSampleRate;
    double env = std::exp(-decay * t);  // plucky decay
    if (i < attack) env *= static_cast<double>(i) / attack;
    if (i >= frames - release)
      env *= static_cast<double>(frames - i) / release;
    double wave = std::sin(w * t) +
                  0.42 * std::exp(-6.0 * t) * std::sin(2.0 * w * t) +
                  0.16 * std::exp(-4.0 * t) * std::sin(3.0 * w * t);
    buffer[start + i] +=
        amplitude * static_cast<float>(env * wave / 1.25);
  }
}

// --- tiny drum kit (deterministic noise, no samples) ------------------------

float noiseSample(unsigned& state) {
  state = state * 1664525u + 1013904223u;
  return static_cast<float>(static_cast<int>(state >> 9) & 0xFFFF) / 32768.0f -
         1.0f;
}

void renderKick(std::vector<float>& buffer, size_t start, float amplitude) {
  const size_t frames =
      std::min(buffer.size() - start, static_cast<size_t>(0.14 * kSampleRate));
  for (size_t i = 0; i < frames; ++i) {
    double t = static_cast<double>(i) / kSampleRate;
    double freq = 110.0 * std::exp(-18.0 * t) + 44.0;  // pitch drop thump
    double env = std::exp(-22.0 * t);
    buffer[start + i] += amplitude * static_cast<float>(
        env * std::sin(2.0 * kPi * freq * t));
  }
}

void renderSnare(std::vector<float>& buffer, size_t start, float amplitude) {
  const size_t frames =
      std::min(buffer.size() - start, static_cast<size_t>(0.09 * kSampleRate));
  unsigned rng = 0xBEEF;
  for (size_t i = 0; i < frames; ++i) {
    double t = static_cast<double>(i) / kSampleRate;
    double env = std::exp(-30.0 * t);
    float body = static_cast<float>(std::sin(2.0 * kPi * 190.0 * t)) * 0.5f;
    buffer[start + i] += amplitude * static_cast<float>(env) *
                         (0.7f * noiseSample(rng) + body);
  }
}

void renderHat(std::vector<float>& buffer, size_t start, float amplitude) {
  const size_t frames =
      std::min(buffer.size() - start, static_cast<size_t>(0.03 * kSampleRate));
  unsigned rng = 0xC0FFEE;
  float prev = 0.0f;
  for (size_t i = 0; i < frames; ++i) {
    double t = static_cast<double>(i) / kSampleRate;
    double env = std::exp(-70.0 * t);
    float n = noiseSample(rng);
    float hp = n - prev;  // crude highpass for sizzle
    prev = n;
    buffer[start + i] += amplitude * static_cast<float>(env) * hp;
  }
}

size_t secondsToFrames(double seconds) {
  return static_cast<size_t>(seconds * kSampleRate);
}

}  // namespace

// ---------------------------------------------------------------------------
// Synthesis
// ---------------------------------------------------------------------------

std::vector<float> AudioEngine::synthesizeStack(const std::vector<int>& midis,
                                                double seconds) {
  std::vector<float> buffer(secondsToFrames(seconds), 0.0f);
  if (midis.empty()) return buffer;
  // Normalize by note count to prevent clipping.
  const float amp = kGain / static_cast<float>(midis.size());
  for (int midi : midis) renderNote(buffer, 0, buffer.size(), midi, amp);
  return buffer;
}

std::vector<float> AudioEngine::synthesizeMelody(const std::vector<int>& midis,
                                                 double perNote) {
  if (midis.empty()) return {};
  const size_t spacing = secondsToFrames(perNote);
  const size_t noteLen = std::max<size_t>(1, spacing + spacing / 2);
  std::vector<float> buffer(spacing * midis.size() + noteLen, 0.0f);
  for (size_t k = 0; k < midis.size(); ++k)
    renderNote(buffer, k * spacing, noteLen, midis[k], kGain * 0.8f);
  return buffer;
}

std::vector<float> AudioEngine::synthesizeBoardSpans(
    const std::vector<std::vector<SeqNote>>& columns, double bpm,
    int subdivisions, bool strum) {
  const size_t ncols = columns.size();
  if (ncols == 0) return {};
  // A 0 BPM call is the old quick preview. Otherwise every position is a
  // beat (or a subdivision of one), which makes the tempo control honest.
  const double perPosition = bpm > 0.0
                                 ? 60.0 / bpm / std::max(1, subdivisions)
                                 : std::min(0.45, 3.6 / static_cast<double>(ncols));
  const size_t spacing = secondsToFrames(perPosition);
  std::vector<float> buffer(spacing * ncols, 0.0f);
  for (size_t t = 0; t < ncols; ++t) {
    if (columns[t].empty()) continue;  // rest
    const float amp = kGain / static_cast<float>(columns[t].size());
    std::vector<SeqNote> stack = columns[t];
    std::sort(stack.begin(), stack.end(),
              [](const SeqNote& a, const SeqNote& b) { return a.midi < b.midi; });
    for (size_t i = 0; i < stack.size(); ++i) {
      const int span =
          std::max(1, std::min(stack[i].span, static_cast<int>(ncols - t)));
      // Held notes ring as one long envelope, decaying gently instead of
      // retriggering every beat.
      const size_t noteLen =
          std::max<size_t>(1, spacing * span - spacing / 15);
      const double decay = 2.4 / std::sqrt(static_cast<double>(span));
      // A tiny low-to-high rake is enough to make tutorial chords feel
      // played rather than mechanically dropped all at once.
      const size_t rake = strum ? std::min(spacing / 3, i * spacing / 20) : 0;
      if (t * spacing + rake < buffer.size())
        renderNote(buffer, t * spacing + rake,
                   std::min(noteLen, buffer.size() - t * spacing - rake),
                   stack[i].midi, amp, decay);
    }
  }
  return buffer;
}

std::vector<float> AudioEngine::synthesizeBoard(
    const std::vector<std::vector<int>>& columnMidis, double bpm,
    int subdivisions, bool strum) {
  std::vector<std::vector<SeqNote>> columns(columnMidis.size());
  for (size_t t = 0; t < columnMidis.size(); ++t)
    for (int midi : columnMidis[t]) columns[t].push_back({midi, 1});
  return synthesizeBoardSpans(columns, bpm, subdivisions, strum);
}

std::vector<float> AudioEngine::synthesizeLoopSpans(
    const std::vector<std::vector<SeqNote>>& columns, bool withDrums,
    double bpm, int subdivisions, bool strum) {
  std::vector<float> buffer =
      synthesizeBoardSpans(columns, bpm, subdivisions, strum);
  const size_t ncols = columns.size();
  if (buffer.empty() || ncols == 0) return buffer;
  if (withDrums) {
    const size_t spacing = buffer.size() / ncols;
    for (size_t i = 0; i < ncols; ++i) {
      size_t at = i * spacing;
      // Simple boom-bap, with hats landing a little late. On double-time
      // boards a position is an eighth-note, so the same logic still locks.
      if (i % (2 * std::max(1, subdivisions)) == 0)
        renderKick(buffer, at, 0.42f);
      else if (i % (2 * std::max(1, subdivisions)) == std::max(1, subdivisions))
        renderSnare(buffer, at, 0.24f);
      renderHat(buffer, at, 0.075f);
      if (at + spacing * 11 / 20 < buffer.size())
        renderHat(buffer, at + spacing * 11 / 20, 0.045f);
    }
  }
  return buffer;
}

std::vector<float> AudioEngine::synthesizeLoop(
    const std::vector<std::vector<int>>& columnMidis, bool withDrums,
    double bpm, int subdivisions, bool strum) {
  std::vector<std::vector<SeqNote>> columns(columnMidis.size());
  for (size_t t = 0; t < columnMidis.size(); ++t)
    for (int midi : columnMidis[t]) columns[t].push_back({midi, 1});
  return synthesizeLoopSpans(columns, withDrums, bpm, subdivisions, strum);
}

std::vector<float> AudioEngine::synthesizeAudition(int targetMidi) {
  std::vector<float> buffer = synthesizeStack({69}, 0.8);  // Reference A4
  buffer.insert(buffer.end(), secondsToFrames(0.5), 0.0f);
  std::vector<float> target = synthesizeStack({targetMidi}, 0.8);
  buffer.insert(buffer.end(), target.begin(), target.end());
  return buffer;
}

// ---------------------------------------------------------------------------
// Playback
// ---------------------------------------------------------------------------

struct AudioEngine::Impl {
  static constexpr size_t kFadeLen = 960;  // 20 ms declick tail

  ma_device device{};
  bool deviceReady = false;
  std::atomic<bool> muted{false};
  std::mutex mutex;
  std::vector<float> current;
  size_t cursor = 0;
  bool looping = false;
  // Fading remainder of an interrupted buffer, so rapid retriggers (e.g.
  // spamming Preview) never cut a waveform mid-cycle and pop.
  std::vector<float> fadeTail;
  size_t fadePos = 0;

  static void dataCallback(ma_device* device, void* output, const void*,
                           ma_uint32 frameCount) {
    auto* impl = static_cast<Impl*>(device->pUserData);
    float* out = static_cast<float*>(output);
    std::memset(out, 0, sizeof(float) * frameCount);
    if (impl->muted.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(impl->mutex);
    size_t written = 0;
    while (written < frameCount && impl->cursor < impl->current.size()) {
      size_t copy = std::min<size_t>(frameCount - written,
                                     impl->current.size() - impl->cursor);
      std::memcpy(out + written, impl->current.data() + impl->cursor,
                  sizeof(float) * copy);
      impl->cursor += copy;
      written += copy;
      if (impl->looping && impl->cursor >= impl->current.size() &&
          !impl->current.empty())
        impl->cursor = 0;  // wrap seamlessly
    }
    if (impl->fadePos < impl->fadeTail.size()) {
      size_t mix = std::min<size_t>(frameCount,
                                    impl->fadeTail.size() - impl->fadePos);
      for (size_t i = 0; i < mix; ++i)
        out[i] += impl->fadeTail[impl->fadePos + i];
      impl->fadePos += mix;
    }
  }
};

AudioEngine::AudioEngine() : impl_(std::make_unique<Impl>()) {}

AudioEngine::~AudioEngine() { shutdown(); }

bool AudioEngine::init() {
  ma_device_config config = ma_device_config_init(ma_device_type_playback);
  config.playback.format = ma_format_f32;
  config.playback.channels = 1;
  config.sampleRate = kSampleRate;
  config.dataCallback = Impl::dataCallback;
  config.pUserData = impl_.get();
  if (ma_device_init(nullptr, &config, &impl_->device) != MA_SUCCESS)
    return false;
  if (ma_device_start(&impl_->device) != MA_SUCCESS) {
    ma_device_uninit(&impl_->device);
    return false;
  }
  impl_->deviceReady = true;
  return true;
}

void AudioEngine::shutdown() {
  if (impl_ && impl_->deviceReady) {
    ma_device_uninit(&impl_->device);
    impl_->deviceReady = false;
  }
}

bool AudioEngine::available() const { return impl_->deviceReady; }

void AudioEngine::setMuted(bool muted) {
  impl_->muted.store(muted, std::memory_order_relaxed);
}

bool AudioEngine::muted() const {
  return impl_->muted.load(std::memory_order_relaxed);
}

void AudioEngine::playLoop(std::vector<float> samples) {
  play(std::move(samples));
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->looping = true;
}

void AudioEngine::queue(std::vector<float> samples) {
  if (!impl_->deviceReady) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  // Idle (or looping, which a jingle should replace): start immediately.
  if (impl_->looping || impl_->cursor >= impl_->current.size()) {
    impl_->looping = false;
    impl_->fadeTail.clear();
    impl_->fadePos = 0;
    impl_->current = std::move(samples);
    impl_->cursor = 0;
    return;
  }
  // Something is sounding: let it finish, then play this.
  impl_->current.erase(impl_->current.begin(),
                       impl_->current.begin() +
                           static_cast<long>(impl_->cursor));
  impl_->cursor = 0;
  impl_->current.insert(impl_->current.end(), samples.begin(),
                        samples.end());
}

void AudioEngine::play(std::vector<float> samples) {
  if (!impl_->deviceReady) return;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->looping = false;
  // Declick: fade out whatever is still sounding instead of cutting it.
  impl_->fadeTail.clear();
  if (impl_->cursor < impl_->current.size()) {
    size_t n =
        std::min(Impl::kFadeLen, impl_->current.size() - impl_->cursor);
    impl_->fadeTail.assign(impl_->current.begin() + impl_->cursor,
                           impl_->current.begin() + impl_->cursor + n);
    for (size_t i = 0; i < n; ++i)
      impl_->fadeTail[i] *= 1.0f - static_cast<float>(i) / n;
  }
  impl_->fadePos = 0;
  impl_->current = std::move(samples);
  impl_->cursor = 0;
}

void AudioEngine::stop() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->current.clear();
  impl_->cursor = 0;
  impl_->looping = false;
  impl_->fadeTail.clear();
  impl_->fadePos = 0;
}

}  // namespace notehand

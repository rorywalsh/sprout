#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sprout/provider.hpp"

namespace {

constexpr uint32_t kDonkeyParameterCount = 2;
constexpr double kPi = 3.14159265358979323846;
constexpr double kDurationSeconds = 0.9;

float clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }

}  // namespace

/**
 * Example one-shot procedural donkey call.
 *
 * Parameter 0 "pitch" and parameter 1 "rasp" are normalized 0..1. The source is
 * deterministic for a given seed and block-size independent: all state advances
 * per sample, never per block.
 */
class DonkeySource final : public sprout::Provider {
 public:
  bool prepare(const sprout_provider_config& config) override {
    if (config.input_channels != 0 || config.output_channels != 2) return false;
    if (config.parameter_count != kDonkeyParameterCount) return false;

    sampleRate_ = config.sample_rate;
    durationSamples_ = (uint64_t)(sampleRate_ * kDurationSeconds);
    randomState_ = config.seed == 0 ? 0x9e3779b97f4a7c15ULL : config.seed;
    pitch_ = 0.5f;
    rasp_ = 0.5f;
    reset();
    return true;
  }

  void setParameter(uint32_t index, float value) override {
    if (index == 0) pitch_ = clamp01(value);
    if (index == 1) rasp_ = clamp01(value);
  }

  int processSource(float* const* output, uint32_t frames) override {
    if (output == nullptr) return 0;

    for (uint32_t frame = 0; frame < frames; ++frame) {
      if (frameIndex_ >= durationSamples_) {
        output[0][frame] = 0.0f;
        output[1][frame] = 0.0f;
        continue;
      }

      const double time = (double)frameIndex_ / sampleRate_;
      const double progress = (double)frameIndex_ / (double)durationSamples_;
      const double attack = std::min(1.0, time / 0.02);
      const double release = std::min(1.0, (double)(durationSamples_ - frameIndex_) /
                                               (0.12 * sampleRate_));
      const double envelope = attack * release * std::sin(kPi * progress);

      const double baseHz = 150.0 + 260.0 * (double)pitch_;
      const double vibrato = 1.0 + 0.03 * std::sin(2.0 * kPi * 5.2 * time);
      advancePhase(phase1_, baseHz * vibrato);
      advancePhase(phase2_, baseHz * 2.02);
      advancePhase(phase3_, baseHz * 3.07);

      const double tone = 0.55 * std::sin(phase1_) + 0.25 * std::sin(phase2_) +
                          0.10 * std::sin(phase3_);
      const double noise = nextNoise();
      const double rasp = (noise - lastNoise_) * (0.1 + 0.9 * (double)rasp_);
      lastNoise_ = noise;

      const double bray = 0.7 + 0.3 * std::sin(2.0 * kPi * 3.3 * time);
      const double signal = (tone + 0.35 * rasp) * envelope * bray * 0.35;
      const double pan = 0.5 + 0.2 * std::sin(2.0 * kPi * 1.7 * time);

      output[0][frame] = (float)(signal * (1.0 - pan));
      output[1][frame] = (float)(signal * pan);
      frameIndex_ += 1;
    }

    return frameIndex_ < durationSamples_ ? 1 : 0;
  }

 private:
  void reset() {
    frameIndex_ = 0;
    phase1_ = 0.0;
    phase2_ = 0.0;
    phase3_ = 0.0;
    lastNoise_ = 0.0;
  }

  void advancePhase(double& phase, double frequency) {
    phase = std::fmod(phase + 2.0 * kPi * frequency / sampleRate_, 2.0 * kPi);
  }

  double nextNoise() {
    randomState_ ^= randomState_ >> 12;
    randomState_ ^= randomState_ << 25;
    randomState_ ^= randomState_ >> 27;
    const uint64_t value = randomState_ * 2685821657736338717ULL;
    return ((double)(value >> 40) / 8388608.0) - 1.0;
  }

  double sampleRate_ = 48000.0;
  uint64_t durationSamples_ = 0;
  uint64_t frameIndex_ = 0;
  uint64_t randomState_ = 1;
  float pitch_ = 0.5f;
  float rasp_ = 0.5f;
  double phase1_ = 0.0;
  double phase2_ = 0.0;
  double phase3_ = 0.0;
  double lastNoise_ = 0.0;
};

SPROUT_SOURCE_PROVIDER(DonkeySource)

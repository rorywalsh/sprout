#include <algorithm>
#include <cmath>

#include "sprout/provider.hpp"

namespace {

constexpr uint32_t kGainParameterCount = 1;
constexpr float kSmoothingSeconds = 0.01f;

float clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }

double gainDbFor(float value) { return -24.0 + 36.0 * (double)clamp01(value); }

double gainLinearFor(float value) { return std::pow(10.0, gainDbFor(value) / 20.0); }

}  // namespace

/**
 * Example stereo gain effect.
 *
 * Parameter 0 "gain" is normalized: 0 -> -24 dB, 0.5 -> -6 dB, 1 -> +12 dB.
 * The provider owns 10 ms smoothing so preview and game stay consistent.
 */
class GainEffect final : public sprout::Provider {
 public:
  bool prepare(const sprout_provider_config& config) override {
    if (config.input_channels != 2 || config.output_channels != 2) return false;
    if (config.parameter_count != kGainParameterCount) return false;

    channels_ = config.output_channels;
    smoothing_ = 1.0 - std::exp(-1.0 / (kSmoothingSeconds * config.sample_rate));
    currentGain_ = gainLinearFor(0.5f);
    targetGain_ = currentGain_;
    return true;
  }

  void setParameter(uint32_t index, float value) override {
    if (index == 0) targetGain_ = gainLinearFor(value);
  }

  void processEffect(const float* const* input, float* const* output,
                     uint32_t frames) override {
    if (input == nullptr || output == nullptr) return;

    for (uint32_t frame = 0; frame < frames; ++frame) {
      currentGain_ += smoothing_ * (targetGain_ - currentGain_);
      for (uint32_t channel = 0; channel < channels_; ++channel) {
        output[channel][frame] = (float)((double)input[channel][frame] * currentGain_);
      }
    }
  }

 private:
  uint32_t channels_ = 2;
  double smoothing_ = 0.0;
  double currentGain_ = 1.0;
  double targetGain_ = 1.0;
};

SPROUT_EFFECT_PROVIDER(GainEffect)

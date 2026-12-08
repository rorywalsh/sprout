#include <algorithm>
#include <cmath>

#include "sprout/provider.hpp"

namespace {

constexpr uint32_t kMultiFilterParameterCount = 4;
constexpr double kPi = 3.14159265358979323846;

float clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }

double lowCutHz(float value) { return 20.0 * std::pow(100.0, (double)clamp01(value)); }
double highCutHz(float value) { return 200.0 * std::pow(100.0, (double)clamp01(value)); }
double resonanceQ(float value) { return 0.5 + 9.5 * (double)clamp01(value); }

/** One RBJ biquad, in direct form II transposed. */
struct Biquad {
  double b0 = 1;
  double b1 = 0;
  double b2 = 0;
  double a1 = 0;
  double a2 = 0;

  void setHighPass(double frequency, double q, double sampleRate) {
    set(true, frequency, q, sampleRate);
  }

  void setLowPass(double frequency, double q, double sampleRate) {
    set(false, frequency, q, sampleRate);
  }

  double process(double input, double& z1, double& z2) const {
    const double output = b0 * input + z1;
    z1 = b1 * input - a1 * output + z2;
    z2 = b2 * input - a2 * output;
    return output;
  }

 private:
  void set(bool highPass, double frequency, double q, double sampleRate) {
    const double safeFrequency =
        std::clamp(frequency, 10.0, sampleRate * 0.45);
    const double omega = 2.0 * kPi * safeFrequency / sampleRate;
    const double cosine = std::cos(omega);
    const double alpha = std::sin(omega) / (2.0 * std::max(q, 0.1));

    const double numerator0 =
        highPass ? (1.0 + cosine) * 0.5 : (1.0 - cosine) * 0.5;
    const double numerator1 = highPass ? -(1.0 + cosine) : (1.0 - cosine);
    const double numerator2 = numerator0;
    const double denominator0 = 1.0 + alpha;

    b0 = numerator0 / denominator0;
    b1 = numerator1 / denominator0;
    b2 = numerator2 / denominator0;
    a1 = (-2.0 * cosine) / denominator0;
    a2 = (1.0 - alpha) / denominator0;
  }
};

}  // namespace

/**
 * Example stereo multi-filter.
 *
 * Parameters, all normalized 0..1:
 *   0 lowCut       high-pass cutoff, 20 Hz .. 2 kHz
 *   1 lowQ         high-pass resonance, Q 0.5 .. 10
 *   2 highCut      low-pass cutoff, 200 Hz .. 20 kHz
 *   3 highQ        low-pass resonance, Q 0.5 .. 10
 *
 * The signal flows high-pass -> low-pass per channel. This is deliberately
 * simple but exercises multiple parameters and per-channel filter state.
 */
class MultiFilter final : public sprout::Provider {
 public:
  bool prepare(const sprout_provider_config& config) override {
    if (config.input_channels != 2 || config.output_channels != 2) return false;
    if (config.parameter_count != kMultiFilterParameterCount) return false;

    sampleRate_ = config.sample_rate;
    lowCut_ = 0.0f;
    lowQ_ = 0.1f;
    highCut_ = 0.8f;
    highQ_ = 0.1f;
    updateCoefficients();
    resetState();
    return true;
  }

  void setParameter(uint32_t index, float value) override {
    switch (index) {
      case 0:
        lowCut_ = clamp01(value);
        break;
      case 1:
        lowQ_ = clamp01(value);
        break;
      case 2:
        highCut_ = clamp01(value);
        break;
      case 3:
        highQ_ = clamp01(value);
        break;
      default:
        return;
    }
    updateCoefficients();
  }

  void processEffect(const float* const* input, float* const* output,
                     uint32_t frames) override {
    if (input == nullptr || output == nullptr) return;

    for (uint32_t frame = 0; frame < frames; ++frame) {
      for (uint32_t channel = 0; channel < 2; ++channel) {
        double sample = input[channel][frame];
        sample = highPass_.process(sample, highState1_[channel],
                                   highState2_[channel]);
        sample = lowPass_.process(sample, lowState1_[channel],
                                  lowState2_[channel]);
        output[channel][frame] = (float)sample;
      }
    }
  }

 private:
  void updateCoefficients() {
    highPass_.setHighPass(lowCutHz(lowCut_), resonanceQ(lowQ_), sampleRate_);
    lowPass_.setLowPass(highCutHz(highCut_), resonanceQ(highQ_), sampleRate_);
  }

  void resetState() {
    for (uint32_t channel = 0; channel < 2; ++channel) {
      highState1_[channel] = 0.0;
      highState2_[channel] = 0.0;
      lowState1_[channel] = 0.0;
      lowState2_[channel] = 0.0;
    }
  }

  double sampleRate_ = 48000.0;
  float lowCut_ = 0.0f;
  float lowQ_ = 0.1f;
  float highCut_ = 0.8f;
  float highQ_ = 0.1f;
  Biquad highPass_;
  Biquad lowPass_;
  double highState1_[2] = {};
  double highState2_[2] = {};
  double lowState1_[2] = {};
  double lowState2_[2] = {};
};

SPROUT_EFFECT_PROVIDER(MultiFilter)

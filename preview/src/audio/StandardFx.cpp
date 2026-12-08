#include "audio/StandardFx.h"

#include <algorithm>
#include <cmath>

namespace sprout::preview {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMaxDelaySeconds = 5.0;

double dbToLinear(double db) { return std::pow(10.0, db / 20.0); }

double clampParam(double value, double minimum, double maximum) {
  if (!std::isfinite(value)) return minimum;
  return std::clamp(value, minimum, maximum);
}

}  // namespace

bool StandardFx::prepare(const std::string& type,
                         const std::map<std::string, double>& params,
                         double sampleRate, uint32_t maxBlockSize,
                         std::string& error) {
  error.clear();
  sampleRate_ = sampleRate > 0 ? sampleRate : 48000;
  maxBlockSize_ = maxBlockSize > 0 ? maxBlockSize : 512;
  prepared_ = false;

  if (type == "gain") {
    type_ = Type::Gain;
  } else if (type == "lowpass") {
    type_ = Type::LowPass;
  } else if (type == "highpass") {
    type_ = Type::HighPass;
  } else if (type == "bandpass") {
    type_ = Type::BandPass;
  } else if (type == "peaking") {
    type_ = Type::Peaking;
  } else if (type == "lowshelf") {
    type_ = Type::LowShelf;
  } else if (type == "highshelf") {
    type_ = Type::HighShelf;
  } else if (type == "compressor") {
    type_ = Type::Compressor;
  } else if (type == "delay") {
    type_ = Type::Delay;
  } else {
    error = "unknown standard FX type \"" + type + "\"";
    return false;
  }

  gainDb_ = 0;
  gainLinear_ = 1;
  cutoffHz_ = 1000;
  q_ = 0.707;
  filterGainDb_ = 0;
  thresholdDb_ = -24;
  ratio_ = 4;
  attackMs_ = 10;
  releaseMs_ = 100;
  kneeDb_ = 6;
  delayMs_ = 250;
  feedback_ = 0.3;
  mix_ = 0.3;
  compressorEnvelope_ = 0;
  delayWrite_ = 0;

  const std::size_t delaySize =
      static_cast<std::size_t>(std::ceil(sampleRate_ * kMaxDelaySeconds)) + 1;
  delayLeft_.assign(type_ == Type::Delay ? delaySize : 0, 0.0f);
  delayRight_.assign(type_ == Type::Delay ? delaySize : 0, 0.0f);

  for (const auto& entry : params) setParam(entry.first, entry.second);

  if (type_ == Type::Gain) gainLinear_ = dbToLinear(gainDb_);
  if (type_ != Type::Gain && type_ != Type::Compressor && type_ != Type::Delay) {
    updateBiquad();
  }
  reset();
  prepared_ = true;
  return true;
}

void StandardFx::setParam(const std::string& name, double value) {
  if (name == "gainDb") {
    gainDb_ = clampParam(value, -96.0, 24.0);
    gainLinear_ = dbToLinear(gainDb_);
    if (type_ == Type::Peaking || type_ == Type::LowShelf ||
        type_ == Type::HighShelf) {
      filterGainDb_ = gainDb_;
      updateBiquad();
    }
    return;
  }
  if (name == "cutoffHz") {
    cutoffHz_ = clampParam(value, 20.0, 24000.0);
    updateBiquad();
    return;
  }
  if (name == "q") {
    q_ = clampParam(value, 0.05, 20.0);
    updateBiquad();
    return;
  }
  if (name == "thresholdDb") {
    thresholdDb_ = clampParam(value, -96.0, 0.0);
    return;
  }
  if (name == "ratio") {
    ratio_ = clampParam(value, 1.0, 20.0);
    return;
  }
  if (name == "attackMs") {
    attackMs_ = clampParam(value, 0.0, 1000.0);
    return;
  }
  if (name == "releaseMs") {
    releaseMs_ = clampParam(value, 0.0, 5000.0);
    return;
  }
  if (name == "kneeDb") {
    kneeDb_ = clampParam(value, 0.0, 40.0);
    return;
  }
  if (name == "timeMs") {
    delayMs_ = clampParam(value, 0.0, 5000.0);
    return;
  }
  if (name == "feedback") {
    feedback_ = clampParam(value, 0.0, 0.99);
    return;
  }
  if (name == "mix") {
    mix_ = clampParam(value, 0.0, 1.0);
  }
}

void StandardFx::reset() {
  z1_[0] = z1_[1] = 0;
  z2_[0] = z2_[1] = 0;
  compressorEnvelope_ = 0;
  std::fill(delayLeft_.begin(), delayLeft_.end(), 0.0f);
  std::fill(delayRight_.begin(), delayRight_.end(), 0.0f);
  delayWrite_ = 0;
}

void StandardFx::updateBiquad() {
  if (type_ == Type::Gain || type_ == Type::Compressor || type_ == Type::Delay) {
    return;
  }

  const double frequency = std::clamp(cutoffHz_, 10.0, sampleRate_ * 0.45);
  const double omega = 2.0 * kPi * frequency / sampleRate_;
  const double cosine = std::cos(omega);
  const double sine = std::sin(omega);
  const double alpha = sine / (2.0 * std::max(q_, 0.05));
  const double a = std::pow(10.0, filterGainDb_ / 40.0);
  const double beta = 2.0 * std::sqrt(a) * alpha;

  double b0 = 1;
  double b1 = 0;
  double b2 = 0;
  double a0 = 1;
  double a1 = 0;
  double a2 = 0;

  switch (type_) {
    case Type::LowPass:
      b0 = (1.0 - cosine) * 0.5;
      b1 = 1.0 - cosine;
      b2 = b0;
      a0 = 1.0 + alpha;
      a1 = -2.0 * cosine;
      a2 = 1.0 - alpha;
      break;
    case Type::HighPass:
      b0 = (1.0 + cosine) * 0.5;
      b1 = -(1.0 + cosine);
      b2 = b0;
      a0 = 1.0 + alpha;
      a1 = -2.0 * cosine;
      a2 = 1.0 - alpha;
      break;
    case Type::BandPass:
      b0 = alpha;
      b1 = 0;
      b2 = -alpha;
      a0 = 1.0 + alpha;
      a1 = -2.0 * cosine;
      a2 = 1.0 - alpha;
      break;
    case Type::Peaking:
      b0 = 1.0 + alpha * a;
      b1 = -2.0 * cosine;
      b2 = 1.0 - alpha * a;
      a0 = 1.0 + alpha / a;
      a1 = -2.0 * cosine;
      a2 = 1.0 - alpha / a;
      break;
    case Type::LowShelf:
      b0 = a * ((a + 1.0) - (a - 1.0) * cosine + beta);
      b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cosine);
      b2 = a * ((a + 1.0) - (a - 1.0) * cosine - beta);
      a0 = (a + 1.0) + (a - 1.0) * cosine + beta;
      a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cosine);
      a2 = (a + 1.0) + (a - 1.0) * cosine - beta;
      break;
    case Type::HighShelf:
      b0 = a * ((a + 1.0) + (a - 1.0) * cosine + beta);
      b1 = -2.0 * a * ((a - 1.0) + (a + 1.0) * cosine);
      b2 = a * ((a + 1.0) + (a - 1.0) * cosine - beta);
      a0 = (a + 1.0) - (a - 1.0) * cosine + beta;
      a1 = 2.0 * ((a - 1.0) - (a + 1.0) * cosine);
      a2 = (a + 1.0) - (a - 1.0) * cosine - beta;
      break;
    default:
      return;
  }

  b0_ = b0 / a0;
  b1_ = b1 / a0;
  b2_ = b2 / a0;
  a1_ = a1 / a0;
  a2_ = a2 / a0;
}

void StandardFx::processBiquad(float* left, float* right, uint32_t frames) {
  for (uint32_t frame = 0; frame < frames; frame += 1) {
    double sampleLeft = left[frame];
    const double outputLeft = b0_ * sampleLeft + z1_[0];
    z1_[0] = b1_ * sampleLeft - a1_ * outputLeft + z2_[0];
    z2_[0] = b2_ * sampleLeft - a2_ * outputLeft;
    left[frame] = static_cast<float>(outputLeft);

    double sampleRight = right[frame];
    const double outputRight = b0_ * sampleRight + z1_[1];
    z1_[1] = b1_ * sampleRight - a1_ * outputRight + z2_[1];
    z2_[1] = b2_ * sampleRight - a2_ * outputRight;
    right[frame] = static_cast<float>(outputRight);
  }
}

void StandardFx::processCompressor(float* left, float* right,
                                   uint32_t frames) {
  const double attack =
      1.0 - std::exp(-1.0 / (std::max(attackMs_, 0.1) * 0.001 * sampleRate_));
  const double release =
      1.0 - std::exp(-1.0 / (std::max(releaseMs_, 0.1) * 0.001 * sampleRate_));
  const double slope = 1.0 - 1.0 / std::max(ratio_, 1.0);

  for (uint32_t frame = 0; frame < frames; frame += 1) {
    const double detector =
        std::max(std::fabs((double)left[frame]), std::fabs((double)right[frame]));
    const double coefficient = detector > compressorEnvelope_ ? attack : release;
    compressorEnvelope_ += coefficient * (detector - compressorEnvelope_);

    const double envelopeDb =
        20.0 * std::log10(std::max(compressorEnvelope_, 1.0e-9));
    const double over = envelopeDb - thresholdDb_;
    double reductionDb = 0.0;
    if (over > kneeDb_ * 0.5) {
      reductionDb = -over * slope;
    } else if (over > -kneeDb_ * 0.5) {
      const double kneeInput = over + kneeDb_ * 0.5;
      reductionDb = -slope * kneeInput * kneeInput / (2.0 * std::max(kneeDb_, 1.0));
    }
    const double gain = dbToLinear(reductionDb);
    left[frame] = static_cast<float>(left[frame] * gain);
    right[frame] = static_cast<float>(right[frame] * gain);
  }
}

void StandardFx::processDelay(float* left, float* right, uint32_t frames) {
  if (delayLeft_.empty() || delayRight_.empty()) return;
  const std::size_t size = delayLeft_.size();

  for (uint32_t frame = 0; frame < frames; frame += 1) {
    const std::size_t delaySamples = std::clamp<std::size_t>(
        static_cast<std::size_t>(std::max(0.0, delayMs_) * 0.001 * sampleRate_),
        1, size - 1);
    const std::size_t read =
        (delayWrite_ + size - delaySamples) % size;

    const float wetLeft = delayLeft_[read];
    const float wetRight = delayRight_[read];
    delayLeft_[delayWrite_] =
        static_cast<float>(left[frame] + wetLeft * feedback_);
    delayRight_[delayWrite_] =
        static_cast<float>(right[frame] + wetRight * feedback_);

    left[frame] = static_cast<float>(left[frame] * (1.0 - mix_) + wetLeft * mix_);
    right[frame] =
        static_cast<float>(right[frame] * (1.0 - mix_) + wetRight * mix_);
    delayWrite_ = (delayWrite_ + 1) % size;
  }
}

void StandardFx::process(float* left, float* right, uint32_t frames) {
  if (!prepared_ || left == nullptr || right == nullptr || frames == 0) return;

  switch (type_) {
    case Type::Gain:
      for (uint32_t frame = 0; frame < frames; frame += 1) {
        left[frame] = static_cast<float>(left[frame] * gainLinear_);
        right[frame] = static_cast<float>(right[frame] * gainLinear_);
      }
      break;
    case Type::Compressor:
      processCompressor(left, right, frames);
      break;
    case Type::Delay:
      processDelay(left, right, frames);
      break;
    default:
      processBiquad(left, right, frames);
      break;
  }
}

}  // namespace sprout::preview

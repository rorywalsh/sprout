#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace sprout::preview {

/** Built-in standard FX used by the preview engine (FX-1…FX-3). */
class StandardFx {
 public:
  bool prepare(const std::string& type,
               const std::map<std::string, double>& params, double sampleRate,
               uint32_t maxBlockSize, std::string& error);
  void setParam(const std::string& name, double value);
  void process(float* left, float* right, uint32_t frames);
  void reset();

 private:
  enum class Type {
    Gain,
    LowPass,
    HighPass,
    BandPass,
    Peaking,
    LowShelf,
    HighShelf,
    Compressor,
    Delay,
  };

  void updateBiquad();
  void processBiquad(float* left, float* right, uint32_t frames);
  void processCompressor(float* left, float* right, uint32_t frames);
  void processDelay(float* left, float* right, uint32_t frames);

  Type type_ = Type::Gain;
  bool prepared_ = false;
  double sampleRate_ = 48000;
  uint32_t maxBlockSize_ = 512;

  double gainDb_ = 0;
  double gainLinear_ = 1;

  double cutoffHz_ = 1000;
  double q_ = 0.707;
  double filterGainDb_ = 0;
  double b0_ = 1;
  double b1_ = 0;
  double b2_ = 0;
  double a1_ = 0;
  double a2_ = 0;
  double z1_[2] = {};
  double z2_[2] = {};

  double thresholdDb_ = -24;
  double ratio_ = 4;
  double attackMs_ = 10;
  double releaseMs_ = 100;
  double kneeDb_ = 6;
  double compressorEnvelope_ = 0;

  double delayMs_ = 250;
  double feedback_ = 0.3;
  double mix_ = 0.3;
  std::vector<float> delayLeft_;
  std::vector<float> delayRight_;
  std::size_t delayWrite_ = 0;
};

}  // namespace sprout::preview

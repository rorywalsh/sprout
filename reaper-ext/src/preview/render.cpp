#include "preview/render.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace sprout::preview {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::string fnvHex(const std::string& text) {
  std::uint64_t hash = 1469598103934665603ULL;
  for (const unsigned char character : text) {
    hash ^= character;
    hash *= 1099511628211ULL;
  }
  std::ostringstream out;
  out << std::hex << std::setw(16) << std::setfill('0') << hash;
  return out.str();
}

}  // namespace

std::string modeName(PreviewMode mode) {
  switch (mode) {
    case PreviewMode::Realise:
      return "realise";
    case PreviewMode::Render:
      return "render";
    default:
      return "conduct";
  }
}

bool jumpNeedsRender(double crossfadeSec) { return crossfadeSec > 0; }

bool isLiveMappableProperty(const std::string& property) {
  return property == "gainDb" || property == "pan";
}

PreviewEscalation planPreviewMode(bool hasScatter, bool hasCrossfadedJump,
                                  const std::vector<std::string>& parameterProperties) {
  PreviewEscalation result;

  bool render = false;
  if (hasCrossfadedJump) {
    render = true;
    result.reasons.push_back("crossfaded jump needs overlapping playheads");
  }
  for (const std::string& property : parameterProperties) {
    if (isLiveMappableProperty(property)) continue;
    render = true;
    result.reasons.push_back("parameter \"" + property + "\" is not live-mappable");
  }

  if (render) {
    result.mode = PreviewMode::Render;
  } else if (hasScatter) {
    result.mode = PreviewMode::Realise;
    result.reasons.push_back("scatter layer needs realisation");
  } else {
    result.mode = PreviewMode::Conduct;
  }

  return result;
}

std::string renderCacheKey(const std::string& segmentId, const std::string& parameterSet,
                           std::uint32_t seed) {
  return fnvHex(segmentId + "|" + parameterSet + "|" + std::to_string(seed));
}

void equalPowerGains(double position, double& outgoingGain, double& incomingGain) {
  const double clamped = std::clamp(position, 0.0, 1.0);
  outgoingGain = std::cos(clamped * kPi * 0.5);
  incomingGain = std::sin(clamped * kPi * 0.5);
}

std::vector<double> crossfade(const std::vector<double>& outgoing,
                              const std::vector<double>& incoming, int channels,
                              std::size_t fadeFrames) {
  if (channels <= 0) return {};

  const std::size_t outFrames = outgoing.size() / static_cast<std::size_t>(channels);
  const std::size_t inFrames = incoming.size() / static_cast<std::size_t>(channels);
  const std::size_t fade = std::min({fadeFrames, outFrames, inFrames});
  const std::size_t outBefore = outFrames - fade;

  std::vector<double> output((outBefore + inFrames) * static_cast<std::size_t>(channels));

  std::copy(outgoing.begin(),
            outgoing.begin() + static_cast<std::ptrdiff_t>(outBefore *
                                                           static_cast<std::size_t>(channels)),
            output.begin());

  for (std::size_t frame = 0; frame < fade; frame += 1) {
    const double position =
        fade <= 1 ? 1.0
                  : static_cast<double>(frame) / static_cast<double>(fade - 1);
    double outgoingGain = 0;
    double incomingGain = 0;
    equalPowerGains(position, outgoingGain, incomingGain);
    for (int channel = 0; channel < channels; channel += 1) {
      const std::size_t outIndex = (outBefore + frame) * static_cast<std::size_t>(channels) +
                                   static_cast<std::size_t>(channel);
      const std::size_t inIndex =
          frame * static_cast<std::size_t>(channels) + static_cast<std::size_t>(channel);
      output[outIndex] =
          outgoing[outIndex] * outgoingGain + incoming[inIndex] * incomingGain;
    }
  }

  for (std::size_t frame = fade; frame < inFrames; frame += 1) {
    for (int channel = 0; channel < channels; channel += 1) {
      output[(outBefore + frame) * static_cast<std::size_t>(channels) +
             static_cast<std::size_t>(channel)] =
          incoming[frame * static_cast<std::size_t>(channels) +
                   static_cast<std::size_t>(channel)];
    }
  }

  return output;
}

double maxDiscontinuity(const std::vector<double>& samples, int channels) {
  if (channels <= 0) return 0;
  const std::size_t frames = samples.size() / static_cast<std::size_t>(channels);
  double maximum = 0;

  for (std::size_t frame = 1; frame < frames; frame += 1) {
    for (int channel = 0; channel < channels; channel += 1) {
      const double previous =
          samples[(frame - 1) * static_cast<std::size_t>(channels) +
                  static_cast<std::size_t>(channel)];
      const double current = samples[frame * static_cast<std::size_t>(channels) +
                                     static_cast<std::size_t>(channel)];
      maximum = std::max(maximum, std::fabs(current - previous));
    }
  }

  return maximum;
}

std::vector<std::string> residualApproximations() {
  return {
      "no 3D placement: preview is stereo, every runtime spatialises spawns",
      "bank FX are approximated by registered providers, never loaded raw",
      "playlist cooldown/shuffle state starts from a fresh seed",
      "complex jump crossfades reuse one event render per preview session",
  };
}

}  // namespace sprout::preview

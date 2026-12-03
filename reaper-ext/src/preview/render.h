#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sprout::preview {

/** Preview escalation modes (plan §8.3, EXP-24). */
enum class PreviewMode { Conduct, Realise, Render };

std::string modeName(PreviewMode mode);

struct PreviewEscalation {
  PreviewMode mode = PreviewMode::Conduct;
  std::vector<std::string> reasons;
};

/** Choose the cheapest mode that can faithfully preview the event (EXP-24). */
PreviewEscalation planPreviewMode(bool hasScatter, bool hasCrossfadedJump,
                                  const std::vector<std::string>& parameterProperties);

/** A positive crossfade overlaps two playheads, so it must render (JMP-2). */
bool jumpNeedsRender(double crossfadeSec);

/** REAPER can drive gain and pan live; everything else needs realise/render. */
bool isLiveMappableProperty(const std::string& property);

/** Stable render cache key `(segment, parameter-set, seed)` as 16 hex chars. */
std::string renderCacheKey(const std::string& segmentId, const std::string& parameterSet,
                           std::uint32_t seed);

/** Equal-power gains for a crossfade position in [0, 1]. */
void equalPowerGains(double position, double& outgoingGain, double& incomingGain);

/**
 * Equal-power crossfade between a tail and the following head, sample-exact.
 * The result is `outgoing` up to the fade, the mixed region, then the rest of
 * `incoming`. `channels` is the interleaved channel count (1 or 2) and both
 * inputs must use it.
 */
std::vector<double> crossfade(const std::vector<double>& outgoing,
                              const std::vector<double>& incoming, int channels,
                              std::size_t fadeFrames);

/** Largest absolute sample-to-sample step across an interleaved buffer. */
double maxDiscontinuity(const std::vector<double>& samples, int channels);

/** Above this, a transition is treated as an audible click (AC-22). */
constexpr double kClickThreshold = 0.2;

/** Residual approximations preview always reports (EXP-24). */
std::vector<std::string> residualApproximations();

}  // namespace sprout::preview

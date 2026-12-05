#pragma once

#include <functional>
#include <string>

#include "layout/layout.h"

namespace sprout::preview_session {

/** Resolves a possibly relative item path to an absolute audio path. */
using AudioPathResolver = std::function<std::string(const std::string&)>;

/**
 * Build the single-event bank.json used by the preview plugin. Segment times
 * are normalised to the start of the audio file the plugin will read.
 */
std::string buildBankJson(const layout::LayoutBank& bank,
                          const layout::LayoutEvent& event,
                          const AudioPathResolver& resolveAudio);

/** Build the small session file the plugin watches for changes. */
std::string buildSessionJson(const std::string& bankPath,
                             const std::string& eventId,
                             const std::string& segmentId,
                             bool startPlaying);

}  // namespace sprout::preview_session

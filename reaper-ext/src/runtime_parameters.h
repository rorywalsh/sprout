#pragma once

#include <string>

#include "platform.h"

namespace sprout::runtime_parameters {

struct Result {
  bool ok = false;
  std::string message;
};

/** Manage SPROUT_PARAMS on a bank, event or group folder. */
Result edit(MediaTrack* track);

/**
 * Expose one provider parameter of an extension FX. Used by the extension FX
 * editor's inline "expose" command.
 */
Result exposeFx(MediaTrack* track, const std::string& fxId,
                const std::string& groupId, const std::string& providerId);

}  // namespace sprout::runtime_parameters

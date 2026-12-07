#pragma once

#include <string>

#include "platform.h"

namespace sprout::properties_ui {

struct Result {
  bool ok = false;
  std::string message;
};

/** Edit the bank name and bank-scoped reverb send. */
Result editBank(MediaTrack* track);

/** Add, remove and edit canonical core FX on an event or group folder. */
Result editBankFx(MediaTrack* track);

/** Add, remove and edit provider-backed extension FX on an event or group folder. */
Result editExtensionFx(MediaTrack* track);

/** Slider-based editor for a playlist layer track. */
Result editPlaylist(MediaTrack* track);

/** Slider-based editor for a scatter layer track. */
Result editScatter(MediaTrack* track);

}  // namespace sprout::properties_ui

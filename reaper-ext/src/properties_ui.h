#pragma once

#include <string>

#include "platform.h"

namespace sprout::properties_ui {

struct Result {
  bool ok = false;
  std::string message;
};

/** Slider-based editor for a playlist layer track. */
Result editPlaylist(MediaTrack* track);

/** Slider-based editor for a scatter layer track. */
Result editScatter(MediaTrack* track);

}  // namespace sprout::properties_ui

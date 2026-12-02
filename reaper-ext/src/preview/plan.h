#pragma once

#include <vector>

namespace sprout::preview {

/** One project track's membership in the authoring tree. */
struct TrackScope {
  /** Event ordinal, or -1 for bank/group/non-event tracks. */
  int eventOrdinal = -1;
  /** True for the event folder track itself. */
  bool eventFolder = false;
};

struct IsolationPlan {
  /** Tracks belonging to other events: save their mute state and mute them. */
  std::vector<int> mute;
  /** Target event folder: save its mute state and clear it. */
  std::vector<int> unmute;
};

/** Plan the event-folder isolation used by preview (AC-46). */
IsolationPlan planIsolation(const std::vector<TrackScope>& tracks, int targetEvent);

}  // namespace sprout::preview

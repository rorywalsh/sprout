#include "preview/plan.h"

namespace sprout::preview {

IsolationPlan planIsolation(const std::vector<TrackScope>& tracks, int targetEvent) {
  IsolationPlan plan;
  if (targetEvent < 0) return plan;

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    const TrackScope& track = tracks[index];
    if (track.eventOrdinal < 0) continue;  // buses, returns, bank folders

    if (track.eventOrdinal == targetEvent) {
      if (track.eventFolder) plan.unmute.push_back(static_cast<int>(index));
    } else {
      plan.mute.push_back(static_cast<int>(index));
    }
  }

  return plan;
}

}  // namespace sprout::preview

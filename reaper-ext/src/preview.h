#pragma once

#include <string>

namespace sprout::preview {

struct PreviewResult {
  bool ok = false;
  std::string message;
};

/** Isolate the selected event, loop its start segment and place the cursor. */
PreviewResult start();

/** Restore every mute, loop and cursor changed by preview. */
PreviewResult stop();

/** Seek/loop to the selected region, or the event's start segment. */
PreviewResult jump();

/** REAPER timer callback: advance playlist variations on each loop pass. */
void timerTick();

/** Prompt for a preview seed/spawn rate and re-realise scatter layers. */
PreviewResult scatterSettings();

}  // namespace sprout::preview

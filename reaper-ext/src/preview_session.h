#pragma once

#include <filesystem>
#include <string>

#include "layout/layout.h"

namespace sprout::preview_session {

struct Result {
  bool ok = false;
  std::string message;
};

/**
 * Write the current project/event as a preview bank and session file, then
 * insert or focus the Sprout Player plugin. The plugin watches the session file.
 */
Result previewInPlugin();

/** Host timer callback: write changed fader values to the live file. */
void liveMixTimer();

/** Forget the current preview target. */
void clearLiveMix();

/**
 * Start mirroring the event's event/group/layer track faders to `path`.
 * Called after previewInPlugin writes a session.
 */
void startLiveMix(const layout::LayoutEvent& event,
                  const std::filesystem::path& path);

}  // namespace sprout::preview_session

#pragma once

#include <string>

namespace sprout::preview_session {

struct Result {
  bool ok = false;
  std::string message;
};

/**
 * Write the current project/event as a preview bank and session file, then
 * insert or focus the SproutPreview plugin. The plugin watches the session file.
 */
Result previewInPlugin();

}  // namespace sprout::preview_session

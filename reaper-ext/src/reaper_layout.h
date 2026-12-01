#pragma once

#include <string>
#include <vector>

#include "layout/layout.h"

namespace sprout {

/** Snapshot the current project with the REAPER API and parse the authoring layout. */
layout::ProjectLayout detectReaperLayout();

/** Raw track/folder data, for diagnosing an unexpected layout result. */
std::string describeProjectTracks();

}  // namespace sprout

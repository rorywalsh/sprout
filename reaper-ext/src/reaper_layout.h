#pragma once

#include <string>
#include <vector>

#include "layout/layout.h"

namespace sprout {

/** Snapshot the current project with the REAPER API and parse the authoring layout. */
layout::ProjectLayout detectReaperLayout();

/** Every REAPER region in the project, in project order. */
std::vector<layout::RegionSnapshot> snapshotRegions();

/** Raw track/folder data, for diagnosing an unexpected layout result. */
std::string describeProjectTracks();

}  // namespace sprout

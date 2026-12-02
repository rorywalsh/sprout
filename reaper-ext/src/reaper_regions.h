#pragma once

#include <string>
#include <vector>

#include "platform.h"

namespace sprout::regions {

struct RegionInfo {
  /** REAPER region GUID, still wrapped in braces. */
  std::string guid;
  std::string name;
  double start = 0;
  double end = 0;
  /** Always false on REAPER builds without the modern selection API. */
  bool selected = false;
};

/**
 * Every project region, in project order. Uses the modern region/marker API
 * when present and falls back to EnumProjectMarkers3 + MARKER_GUID on older
 * builds (REAPER 7.34 and earlier). Empty when neither path is available.
 */
std::vector<RegionInfo> listRegions();

/** True when regions can be enumerated by at least one API path. */
bool available();

/** Resolve the modern region API with GetFunc; call on plugin load/unload. */
void load(reaper_plugin_info_t* rec);

}  // namespace sprout::regions

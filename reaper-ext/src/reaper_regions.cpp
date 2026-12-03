#include "reaper_regions.h"

#include <string>
#include <utility>

#include "reaper_api.h"

namespace sprout::regions {
namespace {

// Modern API, resolved with GetFunc so an older REAPER still loads.
using NumFn = int (*)(ReaProject*);
using GetFn = ProjectMarker* (*)(ReaProject*, int, const char*);
using ValueFn = double (*)(ReaProject*, ProjectMarker*, const char*);
using StringFn = bool (*)(ReaProject*, ProjectMarker*, const char*, char*, bool);

NumFn modernGetNum = nullptr;
GetFn modernGet = nullptr;
ValueFn modernGetValue = nullptr;
StringFn modernGetString = nullptr;

bool modernAvailable() {
  return modernGetNum != nullptr && modernGet != nullptr &&
         modernGetValue != nullptr && modernGetString != nullptr;
}

bool legacyAvailable() {
  return CountProjectMarkers != nullptr && EnumProjectMarkers3 != nullptr &&
         GetSetProjectInfo_String != nullptr;
}

std::string modernString(ProjectMarker* marker, const char* key) {
  char buffer[512] = {};
  if (!modernGetString(nullptr, marker, key, buffer, false)) return {};
  return std::string(buffer);
}

std::vector<RegionInfo> modernRegions() {
  std::vector<RegionInfo> regions;
  const int count = modernGetNum(nullptr);
  regions.reserve(static_cast<std::size_t>(count));

  for (int index = 0; index < count; index += 1) {
    ProjectMarker* marker = modernGet(nullptr, index, nullptr);
    if (marker == nullptr) continue;
    if (modernGetValue(nullptr, marker, "B_ISREGION") == 0) continue;

    RegionInfo region;
    region.guid = modernString(marker, "GUID");
    region.name = modernString(marker, "P_NAME");
    region.start = modernGetValue(nullptr, marker, "D_STARTPOS");
    region.end = modernGetValue(nullptr, marker, "D_ENDPOS");
    region.selected = modernGetValue(nullptr, marker, "B_UISEL") != 0;
    if (!region.guid.empty()) regions.push_back(std::move(region));
  }

  return regions;
}

std::vector<RegionInfo> legacyRegions() {
  std::vector<RegionInfo> regions;
  const int count = CountProjectMarkers(nullptr, nullptr, nullptr);

  for (int index = 0; index < count; index += 1) {
    bool isRegion = false;
    double start = 0;
    double end = 0;
    const char* name = nullptr;
    int displayedIndex = 0;
    int color = 0;

    if (!EnumProjectMarkers3(nullptr, index, &isRegion, &start, &end, &name,
                             &displayedIndex, &color)) {
      continue;
    }
    if (!isRegion) continue;

    // `MARKER_GUID:<n>` is keyed by the internal (0-based) index, while
    // EnumProjectMarkers3 reports the displayed number. Try the internal index
    // first, then fall back to the displayed number.
    const auto fetchGuid = [](int key) -> std::string {
      char buffer[512] = {};
      const std::string name = "MARKER_GUID:" + std::to_string(key);
      if (!GetSetProjectInfo_String(nullptr, name.c_str(), buffer, false)) return {};
      return std::string(buffer);
    };
    std::string guid = fetchGuid(index);
    if (guid.empty()) guid = fetchGuid(displayedIndex);
    if (guid.empty()) continue;

    RegionInfo region;
    region.guid = guid;
    region.name = name != nullptr ? name : "";
    region.start = start;
    region.end = end;
    // Older builds have no region-selection query; the cursor picks the region.
    region.selected = false;
    if (!region.guid.empty()) regions.push_back(std::move(region));
  }

  return regions;
}

}  // namespace

void load(reaper_plugin_info_t* rec) {
  if (rec == nullptr) {
    modernGetNum = nullptr;
    modernGet = nullptr;
    modernGetValue = nullptr;
    modernGetString = nullptr;
    return;
  }

  modernGetNum = reinterpret_cast<NumFn>(rec->GetFunc("GetNumRegionsOrMarkers"));
  modernGet = reinterpret_cast<GetFn>(rec->GetFunc("GetRegionOrMarker"));
  modernGetValue =
      reinterpret_cast<ValueFn>(rec->GetFunc("GetRegionOrMarkerInfo_Value"));
  modernGetString =
      reinterpret_cast<StringFn>(rec->GetFunc("GetSetRegionOrMarkerInfo_String"));
}

bool available() { return modernAvailable() || legacyAvailable(); }

std::vector<RegionInfo> listRegions() {
  if (modernAvailable()) return modernRegions();
  if (legacyAvailable()) return legacyRegions();
  return {};
}

}  // namespace sprout::regions

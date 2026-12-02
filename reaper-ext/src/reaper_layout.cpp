#include "reaper_layout.h"

#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "metadata/metadata.h"
#include "reaper_api.h"
#include "reaper_regions.h"

namespace sprout {
namespace {

std::string trackName(MediaTrack* track) {
  char buffer[512] = {};
  if (!GetTrackName(track, buffer, static_cast<int>(sizeof(buffer)))) return {};
  return std::string(buffer);
}

std::string extensionString(MediaTrack* track, const char* key) {
  const std::string fullKey = std::string("P_EXT:") + key;
  char buffer[512] = {};
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) {
    return {};
  }
  return std::string(buffer);
}

std::string regionString(ProjectMarker* marker, const char* key) {
  if (marker == nullptr || regions::getString == nullptr) return {};
  char buffer[512] = {};
  if (!regions::getString(nullptr, marker, key, buffer, false)) {
    return {};
  }
  return std::string(buffer);
}

double regionValue(ProjectMarker* marker, const char* key) {
  if (marker == nullptr || regions::getValue == nullptr) return 0;
  return regions::getValue(nullptr, marker, key);
}

std::vector<layout::TrackSnapshot> snapshotTracks(
    const std::vector<layout::RegionSnapshot>& regions) {
  std::vector<layout::TrackSnapshot> snapshots;
  const int count = CountTracks(nullptr);
  snapshots.reserve(static_cast<std::size_t>(count));

  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;

    layout::TrackSnapshot snapshot;
    snapshot.name = trackName(track);
    snapshot.folderDelta = static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
    snapshot.bankId = extensionString(track, metadata::kBankIdKey);
    snapshot.bankName = extensionString(track, metadata::kBankNameKey);
    snapshot.eventId = extensionString(track, metadata::kEventIdKey);
    snapshot.eventType = extensionString(track, metadata::kEventTypeKey);

    if (!snapshot.eventId.empty()) {
      snapshot.startSegmentId = extensionString(track, metadata::kStartSegmentKey);
      for (const auto& region : regions) {
        const std::string id = extensionString(
            track,
            metadata::regionScopedKey(metadata::kSegmentIdKey, region.guid).c_str());
        const std::string loop = extensionString(
            track,
            metadata::regionScopedKey(metadata::kSegmentLoopKey, region.guid).c_str());
        if (id.empty() && loop.empty()) continue;
        snapshot.segments[region.guid] = {id, loop};
      }
    }

    const int freeMode = static_cast<int>(GetMediaTrackInfo_Value(track, "I_FREEMODE"));
    snapshot.fixedLanes =
        freeMode == 2 ? static_cast<int>(GetMediaTrackInfo_Value(track, "I_NUMFIXEDLANES")) : 0;

    snapshot.itemCount = CountTrackMediaItems(track);
    std::set<int> lanes;
    for (int itemIndex = 0; itemIndex < snapshot.itemCount; itemIndex += 1) {
      MediaItem* item = GetTrackMediaItem(track, itemIndex);
      if (item == nullptr) continue;
      const int lane = static_cast<int>(GetMediaItemInfo_Value(item, "I_FIXEDLANE"));
      if (freeMode == 2 && lane >= 0) lanes.insert(lane);
    }
    snapshot.laneCount = static_cast<int>(lanes.size());

    snapshots.push_back(snapshot);
  }

  return snapshots;
}

}  // namespace

std::vector<layout::RegionSnapshot> snapshotRegions() {
  std::vector<layout::RegionSnapshot> regions;
  if (!sprout::regions::available()) return regions;

  const int count = sprout::regions::getNum(nullptr);
  regions.reserve(static_cast<std::size_t>(count));

  for (int index = 0; index < count; index += 1) {
    ProjectMarker* marker = sprout::regions::get(nullptr, index, nullptr);
    if (marker == nullptr) continue;
    if (regionValue(marker, "B_ISREGION") == 0) continue;

    layout::RegionSnapshot region;
    region.guid = metadata::normaliseRegionGuid(regionString(marker, "GUID"));
    region.name = regionString(marker, "P_NAME");
    region.start = regionValue(marker, "D_STARTPOS");
    region.end = regionValue(marker, "D_ENDPOS");
    if (region.guid.empty()) continue;  // without a GUID the segment cannot be keyed
    regions.push_back(std::move(region));
  }

  return regions;
}

layout::ProjectLayout detectReaperLayout() {
  const std::vector<layout::RegionSnapshot> regions = snapshotRegions();
  return layout::detectLayout(snapshotTracks(regions), regions);
}

std::string describeProjectTracks() {
  const std::vector<layout::RegionSnapshot> regions = snapshotRegions();
  const std::vector<layout::TrackSnapshot> tracks = snapshotTracks(regions);
  std::ostringstream out;
  out << "Sprout track input: " << tracks.size() << " track(s)\n";

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    const auto& track = tracks[index];
    out << "  [" << index << "] \"" << track.name << "\" folderDelta=" << track.folderDelta
        << " items=" << track.itemCount << " lanes=" << track.laneCount;
    if (!track.bankId.empty()) out << " bankId=" << track.bankId;
    if (!track.eventId.empty()) out << " eventId=" << track.eventId;
    if (!track.eventType.empty()) out << " eventType=" << track.eventType;
    if (!track.startSegmentId.empty()) out << " startSegment=" << track.startSegmentId;
    if (!track.segments.empty()) out << " segments=" << track.segments.size();
    out << "\n";
  }

  return out.str();
}

}  // namespace sprout

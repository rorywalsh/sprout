#include "reaper_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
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
  char buffer[8192] = {};
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) {
    return {};
  }
  return std::string(buffer);
}

bool hasScatterMetadata(MediaTrack* track) {
  static const char* keys[] = {
      metadata::kScatterRateKey,       metadata::kScatterRateRandomKey,
      metadata::kScatterMaxCountKey,   metadata::kScatterMaxConcurrentKey,
      metadata::kScatterPanSpreadKey,  metadata::kScatterGainRandomKey,
      metadata::kScatterPitchRandomKey, metadata::kScatterCooldownKey,
      metadata::kScatterAvoidRepeatKey,
  };
  for (const char* key : keys) {
    if (!extensionString(track, key).empty()) return true;
  }
  return false;
}

std::string itemString(MediaItem* item, const char* key) {
  char buffer[1024] = {};
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return {};
  if (!GetSetMediaItemInfo_String(item, key, buffer, false)) return {};
  return std::string(buffer);
}

std::string itemExtensionString(MediaItem* item, const char* key) {
  const std::string fullKey = std::string("P_EXT:") + key;
  return itemString(item, fullKey.c_str());
}

std::string takeString(MediaItem_Take* take, const char* key) {
  char buffer[1024] = {};
  if (take == nullptr || GetSetMediaItemTakeInfo_String == nullptr) return {};
  if (!GetSetMediaItemTakeInfo_String(take, key, buffer, false)) return {};
  return std::string(buffer);
}

std::string trackGuid(MediaTrack* track) {
  if (track == nullptr || GetTrackGUID == nullptr || guidToString == nullptr) return {};
  char buffer[64] = {};
  guidToString(GetTrackGUID(track), buffer);
  return metadata::normaliseGuid(buffer);
}

std::string itemGuid(MediaItem* item) {
  return metadata::normaliseGuid(itemString(item, "GUID"));
}

std::string baseName(const std::string& path) {
  const std::size_t separator = path.find_last_of("\\/");
  std::string name =
      separator == std::string::npos ? path : path.substr(separator + 1);
  const std::size_t extension = name.find_last_of('.');
  if (extension != std::string::npos && extension > 0) name.resize(extension);
  return name;
}

double linearToDb(double linear) {
  const double magnitude = std::fabs(linear);
  if (magnitude <= 1e-7) return -96;
  return std::max(-96.0, std::min(24.0, 20.0 * std::log10(magnitude)));
}

double parseDouble(const std::string& text, double fallback) {
  if (text.empty()) return fallback;
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  return end == text.c_str() ? fallback : value;
}

std::string takeSourceFile(MediaItem_Take* take) {
  if (take == nullptr || GetMediaItemTake_Source == nullptr ||
      GetMediaSourceFileName == nullptr) {
    return {};
  }
  PCM_source* source = GetMediaItemTake_Source(take);
  if (source == nullptr) return {};
  char buffer[2048] = {};
  GetMediaSourceFileName(source, buffer, static_cast<int>(sizeof(buffer)));
  return std::string(buffer);
}

std::vector<layout::TrackSnapshot> snapshotTracks(
    const std::vector<layout::RegionSnapshot>& regions) {
  std::vector<layout::TrackSnapshot> snapshots;
  const int count = CountTracks(nullptr);
  snapshots.reserve(static_cast<std::size_t>(count));

  std::vector<int> deltas(static_cast<std::size_t>(count), 0);
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track != nullptr) {
      deltas[static_cast<std::size_t>(index)] =
          static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
    }
  }

  std::vector<int> parentFxStack;

  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;

    layout::TrackSnapshot snapshot;
    snapshot.name = trackName(track);
    snapshot.trackIndex = index;
    snapshot.folderDelta = deltas[static_cast<std::size_t>(index)];
    int parentFxCount = 0;
    for (const int fxCount : parentFxStack) parentFxCount += fxCount;
    snapshot.parentFxCount = parentFxCount;
    snapshot.bankId = extensionString(track, metadata::kBankIdKey);
    snapshot.bankName = extensionString(track, metadata::kBankNameKey);
    const std::string reverbKey =
        std::string(metadata::kBankParameterPrefix) + "reverbSend";
    snapshot.bankReverbSend = extensionString(track, reverbKey.c_str());
    snapshot.eventId = extensionString(track, metadata::kEventIdKey);
    snapshot.eventType = extensionString(track, metadata::kEventTypeKey);
    snapshot.eventSlug = extensionString(track, metadata::kEventSlugKey);
    snapshot.defaultCrossfadeSec = parseDouble(
        extensionString(track, metadata::kDefaultCrossfadeKey), 0.05);
    snapshot.edgeFadeSec =
        parseDouble(extensionString(track, metadata::kEdgeFadeKey), 0.005);
    snapshot.eventCooldownSec =
        parseDouble(extensionString(track, metadata::kEventCooldownKey), 0.0);
    snapshot.groupId = extensionString(track, metadata::kGroupIdKey);
    snapshot.fxSpec = extensionString(track, metadata::kFxKey);
    snapshot.extFxSpec = extensionString(track, metadata::kExtFxKey);
    snapshot.paramsSpec = extensionString(track, metadata::kParamsKey);
    snapshot.layerSlug = extensionString(track, metadata::kLayerSlugKey);
    snapshot.layerId = extensionString(track, metadata::kLayerIdKey);
    if (snapshot.layerId.empty()) snapshot.layerId = trackGuid(track);
    snapshot.trackFxCount = TrackFX_GetCount != nullptr ? TrackFX_GetCount(track) : 0;
    snapshot.gainDb = linearToDb(GetMediaTrackInfo_Value(track, "D_VOL"));
    snapshot.pan =
        std::max(-1.0, std::min(1.0, GetMediaTrackInfo_Value(track, "D_PAN")));
    const std::string playlistMode =
        extensionString(track, metadata::kPlaylistModeKey);
    snapshot.playlistMode = playlistMode.empty() ? "random" : playlistMode;
    const std::string avoidRepeat =
        extensionString(track, metadata::kPlaylistAvoidRepeatKey);
    snapshot.avoidImmediateRepeat =
        avoidRepeat != "0" && avoidRepeat != "false";
    snapshot.playlistSelector =
        extensionString(track, metadata::kPlaylistSelectorKey);
    snapshot.playlistDefaultGroup =
        extensionString(track, metadata::kPlaylistDefaultGroupKey);
    const std::string playlistGroups =
        extensionString(track, metadata::kPlaylistGroupsKey);
    if (!playlistGroups.empty()) {
      std::vector<metadata::Issue> groupIssues;
      metadata::parsePlaylistGroups(playlistGroups, snapshot.playlistGroups,
                                    groupIssues);
    }

    snapshot.scatter = hasScatterMetadata(track);
    snapshot.scatterRate = parseDouble(
        extensionString(track, metadata::kScatterRateKey), 4.0);
    snapshot.scatterRateRandom = parseDouble(
        extensionString(track, metadata::kScatterRateRandomKey), 0.25);
    snapshot.scatterMaxCount = static_cast<int>(parseDouble(
        extensionString(track, metadata::kScatterMaxCountKey), 0.0));
    snapshot.scatterMaxConcurrent = static_cast<int>(parseDouble(
        extensionString(track, metadata::kScatterMaxConcurrentKey), 8.0));
    snapshot.scatterPanSpread = parseDouble(
        extensionString(track, metadata::kScatterPanSpreadKey), 0.5);
    snapshot.scatterGainRandomDb = parseDouble(
        extensionString(track, metadata::kScatterGainRandomKey), 0.0);
    snapshot.scatterPitchRandomSemitones = parseDouble(
        extensionString(track, metadata::kScatterPitchRandomKey), 0.0);
    snapshot.scatterCooldownSec = parseDouble(
        extensionString(track, metadata::kScatterCooldownKey), 0.0);
    const std::string scatterAvoid =
        extensionString(track, metadata::kScatterAvoidRepeatKey);
    snapshot.scatterAvoidRepeat =
        scatterAvoid != "0" && scatterAvoid != "false";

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
      const bool itemMuted = GetMediaItemInfo_Value(item, "B_MUTE") != 0;

      const int lane =
          freeMode == 2 ? static_cast<int>(GetMediaItemInfo_Value(item, "I_FIXEDLANE")) : 0;
      if (freeMode == 2 && lane >= 0) lanes.insert(lane);

      layout::LayoutVariation variation;
      variation.id = itemExtensionString(item, metadata::kVariationIdKey);
      if (variation.id.empty()) variation.id = itemGuid(item);
      variation.slug = itemExtensionString(item, metadata::kVariationSlugKey);
      variation.lane = lane;
      variation.muted = itemMuted;
      variation.group = itemExtensionString(item, metadata::kVariationGroupKey);

      MediaItem_Take* take = GetActiveTake(item);
      variation.audio = takeSourceFile(take);
      variation.name = takeString(take, "P_NAME");
      if (variation.name.empty()) variation.name = baseName(variation.audio);
      PCM_source* source =
          take != nullptr && GetMediaItemTake_Source != nullptr
              ? GetMediaItemTake_Source(take)
              : nullptr;
      variation.sourceLength = source != nullptr ? source->GetLength() : 0;
      variation.item = item;
      variation.position = GetMediaItemInfo_Value(item, "D_POSITION");
      variation.length = GetMediaItemInfo_Value(item, "D_LENGTH");
      variation.loop = GetMediaItemInfo_Value(item, "B_LOOPSRC") != 0;
      variation.fadeInSec =
          std::max(0.0, GetMediaItemInfo_Value(item, "D_FADEINLEN"));
      variation.fadeOutSec =
          std::max(0.0, GetMediaItemInfo_Value(item, "D_FADEOUTLEN"));
      variation.fadeInShape =
          static_cast<int>(GetMediaItemInfo_Value(item, "C_FADEINSHAPE"));
      variation.fadeOutShape =
          static_cast<int>(GetMediaItemInfo_Value(item, "C_FADEOUTSHAPE"));
      if (take != nullptr && GetMediaItemTakeInfo_Value != nullptr) {
        variation.startOffset = GetMediaItemTakeInfo_Value(take, "D_STARTOFFS");
        variation.playrate = GetMediaItemTakeInfo_Value(take, "D_PLAYRATE");
        if (variation.playrate <= 0) variation.playrate = 1;
        if (TakeFX_GetCount != nullptr) variation.takeFxCount = TakeFX_GetCount(take);

        const double itemVolume = GetMediaItemInfo_Value(item, "D_VOL");
        const double takeVolume = GetMediaItemTakeInfo_Value(take, "D_VOL");
        variation.gainDb = linearToDb(itemVolume * takeVolume);
        variation.pan = std::max(
            -1.0, std::min(1.0, GetMediaItemTakeInfo_Value(take, "D_PAN")));
        const std::string weight =
            itemExtensionString(item, metadata::kVariationWeightKey);
        if (!weight.empty()) variation.weight = parseDouble(weight, 1.0);
      }
      snapshot.variations.push_back(variation);
    }
    snapshot.laneCount = static_cast<int>(lanes.size());

    snapshots.push_back(snapshot);

    const int delta = deltas[static_cast<std::size_t>(index)];
    if (delta > 0) {
      for (int level = 0; level < delta; level += 1) {
        parentFxStack.push_back(snapshot.trackFxCount);
      }
    } else if (delta < 0) {
      for (int level = 0; level < -delta && !parentFxStack.empty(); level += 1) {
        parentFxStack.pop_back();
      }
    }
  }

  return snapshots;
}

}  // namespace

std::vector<layout::RegionSnapshot> snapshotRegions() {
  std::vector<layout::RegionSnapshot> regions;
  for (const auto& info : sprout::regions::listRegions()) {
    layout::RegionSnapshot region;
    region.guid = metadata::normaliseRegionGuid(info.guid);
    region.name = info.name;
    region.start = info.start;
    region.end = info.end;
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

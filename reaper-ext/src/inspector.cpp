#include "inspector.h"

#include <string>
#include <vector>

#include "metadata/metadata.h"
#include "properties_ui.h"
#include "reaper_api.h"
#include "runtime_parameters.h"

namespace sprout::inspector {
namespace {

std::string trackString(MediaTrack* track, const char* key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[1024] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

std::vector<int> trackDepths(int count) {
  std::vector<int> depths(static_cast<std::size_t>(count), 0);
  int depth = 0;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;
    depths[static_cast<std::size_t>(index)] = depth;
    depth += static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
    if (depth < 0) depth = 0;
  }
  return depths;
}

int subtreeEnd(const std::vector<int>& depths, int start) {
  const int depth = depths[static_cast<std::size_t>(start)];
  int end = start;
  for (std::size_t index = static_cast<std::size_t>(start + 1); index < depths.size();
       index += 1) {
    if (depths[index] <= depth) break;
    end = static_cast<int>(index);
  }
  return end;
}

MediaTrack* enclosingBank(MediaTrack* track) {
  if (track == nullptr) return nullptr;

  const int count = CountTracks(nullptr);
  const std::vector<int> depths = trackDepths(count);
  int selected = -1;
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == track) {
      selected = index;
      break;
    }
  }
  if (selected < 0) return nullptr;

  for (int index = 0; index < count; index += 1) {
    if (depths[static_cast<std::size_t>(index)] != 0) continue;
    MediaTrack* bank = GetTrack(nullptr, index);
    if (bank == nullptr) continue;
    if (trackString(bank, metadata::kBankIdKey).empty() &&
        trackString(bank, metadata::kBankNameKey).empty()) {
      continue;
    }
    if (selected >= index && selected <= subtreeEnd(depths, index)) return bank;
  }
  return nullptr;
}

}  // namespace

MediaTrack* activeTrack() {
  if (GetLastTouchedTrack != nullptr) {
    MediaTrack* track = GetLastTouchedTrack();
    if (track != nullptr) return track;
  }
  if (GetSelectedTrack == nullptr) return nullptr;
  return GetSelectedTrack(nullptr, 0);
}

MediaTrack* trackUnderMouse() {
  if (GetMousePosition != nullptr && GetTrackFromPoint != nullptr) {
    int x = 0;
    int y = 0;
    GetMousePosition(&x, &y);
    MediaTrack* track = GetTrackFromPoint(x, y, nullptr);
    if (track != nullptr) return track;
  }
  return activeTrack();
}

bool hasScatterMetadata(MediaTrack* track) {
  static const char* keys[] = {
      metadata::kScatterRateKey,        metadata::kScatterRateRandomKey,
      metadata::kScatterMaxCountKey,    metadata::kScatterMaxConcurrentKey,
      metadata::kScatterPanSpreadKey,   metadata::kScatterGainRandomKey,
      metadata::kScatterPitchRandomKey, metadata::kScatterCooldownKey,
      metadata::kScatterAvoidRepeatKey,
  };
  for (const char* key : keys) {
    if (!trackString(track, key).empty()) return true;
  }
  return false;
}

bool isPlaylistLayer(MediaTrack* track) {
  if (track == nullptr || !isInsideEvent(track)) return false;
  if (hasScatterMetadata(track)) return false;
  const int freeMode = static_cast<int>(GetMediaTrackInfo_Value(track, "I_FREEMODE"));
  if (freeMode != 2) return false;
  return GetMediaTrackInfo_Value(track, "I_NUMFIXEDLANES") > 1;
}

bool isScatterLayer(MediaTrack* track) {
  if (track == nullptr || !isInsideEvent(track)) return false;
  if (hasScatterMetadata(track)) return CountTrackMediaItems(track) > 0;
  const int freeMode = static_cast<int>(GetMediaTrackInfo_Value(track, "I_FREEMODE"));
  if (freeMode == 2) return false;
  return CountTrackMediaItems(track) > 1;
}

bool isBank(MediaTrack* track) {
  return track != nullptr && enclosingBank(track) == track;
}

bool isBankFxHost(MediaTrack* track) {
  MediaTrack* bank = enclosingBank(track);
  if (track == nullptr || bank == nullptr || bank == track) return false;

  const int folderDelta = static_cast<int>(
      GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
  const int count = CountTracks(nullptr);
  const std::vector<int> depths = trackDepths(count);
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) != track) continue;
    const int depth = depths[static_cast<std::size_t>(index)];
    if (depth == 1) return true;  // event folder, even when still empty
    if (depth == 2) {
      // A group folder, or an empty group track carrying a group id.
      return folderDelta > 0 ||
             !trackString(track, metadata::kGroupIdKey).empty();
    }
    return false;
  }
  return false;
}

bool isInsideEvent(MediaTrack* track) {
  if (track == nullptr) return false;
  const int count = CountTracks(nullptr);
  const std::vector<int> depths = trackDepths(count);
  int selected = -1;
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == track) {
      selected = index;
      break;
    }
  }
  if (selected < 0) return false;

  for (int index = 0; index < count; index += 1) {
    if (depths[static_cast<std::size_t>(index)] != 1) continue;
    MediaTrack* eventTrack = GetTrack(nullptr, index);
    if (eventTrack == nullptr) continue;
    const bool folder =
        GetMediaTrackInfo_Value(eventTrack, "I_FOLDERDEPTH") > 0;
    const std::string eventId = trackString(eventTrack, "SPROUT_EVENT_ID");
    if (!folder && eventId.empty()) continue;
    if (selected >= index && selected <= subtreeEnd(depths, index)) return true;
  }
  return false;
}

Result editBank(MediaTrack* track) {
  MediaTrack* bank = enclosingBank(track);
  if (bank == nullptr) {
    return {false, "Sprout: select a track inside a bank folder."};
  }
  const properties_ui::Result result = properties_ui::editBank(bank);
  return {result.ok, result.message};
}

Result editBankFx(MediaTrack* track) {
  if (!isBankFxHost(track)) {
    return {false, "Sprout: select an event or group folder track."};
  }
  const properties_ui::Result result = properties_ui::editBankFx(track);
  return {result.ok, result.message};
}

Result editExtensionFx(MediaTrack* track) {
  if (!isBankFxHost(track)) {
    return {false, "Sprout: select an event or group folder track."};
  }
  const properties_ui::Result result = properties_ui::editExtensionFx(track);
  return {result.ok, result.message};
}

bool isRuntimeParameterHost(MediaTrack* track) {
  return isBank(track) || isBankFxHost(track);
}

Result editRuntimeParameters(MediaTrack* track) {
  if (!isRuntimeParameterHost(track)) {
    return {false, "Sprout: select a bank, event or group folder."};
  }
  const runtime_parameters::Result result = runtime_parameters::edit(track);
  return {result.ok, result.message};
}

Result editPlaylist(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select a playlist layer track."};
  }
  if (!isPlaylistLayer(track)) {
    return {false, "Sprout: the selected track is not a fixed-lane playlist layer."};
  }
  const properties_ui::Result result = properties_ui::editPlaylist(track);
  return {result.ok, result.message};
}

Result editScatter(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select a scatter layer track."};
  }
  if (!isScatterLayer(track)) {
    return {false, "Sprout: the selected track is not a scatter layer."};
  }
  const properties_ui::Result result = properties_ui::editScatter(track);
  return {result.ok, result.message};
}

}  // namespace sprout::inspector

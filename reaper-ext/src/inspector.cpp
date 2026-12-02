#include "inspector.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "metadata/metadata.h"
#include "preview.h"
#include "reaper_api.h"

namespace sprout::inspector {
namespace {

std::string trackString(MediaTrack* track, const char* key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[1024] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

void setTrackString(MediaTrack* track, const char* key, const std::string& value) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaTrackInfo_String(track, fullKey.c_str(),
                              const_cast<char*>(value.c_str()), true);
}

std::string itemString(MediaItem* item, const char* key) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return {};
  char buffer[1024] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaItemInfo_String(item, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

void setItemString(MediaItem* item, const char* key, const std::string& value) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaItemInfo_String(item, fullKey.c_str(),
                             const_cast<char*>(value.c_str()), true);
}

std::string takeName(MediaItem* item) {
  if (item == nullptr || GetActiveTake == nullptr ||
      GetSetMediaItemTakeInfo_String == nullptr) {
    return {};
  }
  MediaItem_Take* take = GetActiveTake(item);
  if (take == nullptr) return {};
  char buffer[512] = {};
  if (!GetSetMediaItemTakeInfo_String(take, "P_NAME", buffer, false)) return {};
  return std::string(buffer);
}

double parseNumber(const std::string& text, double fallback) {
  if (text.empty()) return fallback;
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  return end == text.c_str() ? fallback : value;
}

std::string formatNumber(double value) {
  std::ostringstream out;
  out.precision(9);
  out << value;
  return out.str();
}

bool isYes(const std::string& value) {
  return value == "yes" || value == "true" || value == "1";
}

std::string sanitizeCaption(std::string value) {
  for (char& character : value) {
    if (character == ',' || character == '\n' || character == '\r') character = ' ';
  }
  if (value.size() > 32) value.resize(32);
  return value;
}

std::vector<std::string> splitCsv(const std::string& value) {
  std::vector<std::string> fields;
  std::string current;
  for (const char character : value) {
    if (character == ',') {
      fields.push_back(current);
      current.clear();
    } else {
      current.push_back(character);
    }
  }
  fields.push_back(current);
  return fields;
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

bool isPlaylistLayer(MediaTrack* track) {
  if (track == nullptr || !isInsideEvent(track)) return false;
  const int freeMode = static_cast<int>(GetMediaTrackInfo_Value(track, "I_FREEMODE"));
  if (freeMode != 2) return false;
  return GetMediaTrackInfo_Value(track, "I_NUMFIXEDLANES") > 1;
}

bool isScatterLayer(MediaTrack* track) {
  if (track == nullptr || !isInsideEvent(track)) return false;
  const int freeMode = static_cast<int>(GetMediaTrackInfo_Value(track, "I_FREEMODE"));
  if (freeMode == 2) return false;
  return CountTrackMediaItems(track) > 1;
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

Result editPlaylist(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select a playlist layer track."};
  }
  if (!isPlaylistLayer(track)) {
    return {false, "Sprout: the selected track is not a fixed-lane playlist layer."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  struct ItemRef {
    MediaItem* item = nullptr;
    int lane = 0;
    std::string name;
  };

  std::vector<ItemRef> items;
  const int itemCount = CountTrackMediaItems(track);
  for (int index = 0; index < itemCount; index += 1) {
    MediaItem* item = GetTrackMediaItem(track, index);
    if (item == nullptr) continue;
    ItemRef ref;
    ref.item = item;
    ref.lane = static_cast<int>(GetMediaItemInfo_Value(item, "I_FIXEDLANE"));
    ref.name = sanitizeCaption(takeName(item));
    if (ref.name.empty()) ref.name = "variation";
    ref.name = "L" + std::to_string(ref.lane + 1) + " " + ref.name;
    items.push_back(ref);
  }
  std::sort(items.begin(), items.end(),
            [](const ItemRef& left, const ItemRef& right) {
              return left.lane < right.lane;
            });
  constexpr std::size_t kMaxEditedVariations = 12;
  const bool truncated = items.size() > kMaxEditedVariations;
  if (truncated) items.resize(kMaxEditedVariations);

  std::string mode = trackString(track, metadata::kPlaylistModeKey);
  if (mode.empty()) mode = "random";
  const std::string cooldown = trackString(track, metadata::kPlaylistCooldownKey);
  const std::string avoid = trackString(track, metadata::kPlaylistAvoidRepeatKey);

  std::ostringstream captions;
  captions << "Mode (random/shuffle/round_robin/concurrent),Cooldown seconds,"
              "Avoid repeat (yes/no)";
  std::ostringstream values;
  values << mode << ',' << (cooldown.empty() ? "0" : cooldown) << ','
         << (avoid.empty() || avoid != "0" ? "yes" : "no");

  for (const auto& ref : items) {
    captions << ",Weight: " << ref.name << ",Cooldown: " << ref.name;
    const std::string weight = itemString(ref.item, metadata::kVariationWeightKey);
    const std::string itemCooldown =
        itemString(ref.item, metadata::kVariationCooldownKey);
    values << ',' << (weight.empty() ? "1" : weight) << ',' << itemCooldown;
  }

  const std::string valueText = values.str();
  std::vector<char> buffer(valueText.begin(), valueText.end());
  buffer.push_back('\0');
  if (!GetUserInputs("Sprout: Playlist properties",
                     static_cast<int>(3 + items.size() * 2), captions.str().c_str(),
                     buffer.data(), static_cast<int>(buffer.size()))) {
    return {true, "Sprout: playlist properties unchanged."};
  }

  const std::vector<std::string> fields = splitCsv(buffer.data());
  if (fields.size() < 3 + items.size() * 2) {
    return {false, "Sprout: the playlist dialog returned an unexpected value."};
  }

  const std::string newMode = fields[0];
  if (newMode != "random" && newMode != "shuffle" &&
      newMode != "round_robin" && newMode != "concurrent") {
    return {false, "Sprout: playlist mode must be random, shuffle, round_robin or concurrent."};
  }
  const double newCooldown = parseNumber(fields[1], 0);
  if (newCooldown < 0) {
    return {false, "Sprout: playlist cooldown must be zero or positive."};
  }

  for (std::size_t index = 0; index < items.size(); index += 1) {
    const std::string weightText = fields[3 + index * 2];
    const std::string cooldownText = fields[4 + index * 2];
    if (parseNumber(weightText, 1) <= 0) {
      return {false, "Sprout: playlist weights must be greater than zero."};
    }
    if (!cooldownText.empty() && parseNumber(cooldownText, 0) < 0) {
      return {false, "Sprout: variation cooldowns must be zero or positive."};
    }
  }

  setTrackString(track, metadata::kPlaylistModeKey, newMode);
  setTrackString(track, metadata::kPlaylistCooldownKey, formatNumber(newCooldown));
  setTrackString(track, metadata::kPlaylistAvoidRepeatKey,
                 isYes(fields[2]) ? "1" : "0");

  for (std::size_t index = 0; index < items.size(); index += 1) {
    setItemString(items[index].item, metadata::kVariationWeightKey,
                  formatNumber(parseNumber(fields[3 + index * 2], 1)));
    setItemString(items[index].item, metadata::kVariationCooldownKey,
                  fields[4 + index * 2]);
  }

  std::string message = "Sprout: playlist properties updated (" +
                        std::to_string(items.size()) + " variation(s))";
  if (truncated) message += "; only the first 12 lanes were edited";
  message += ".";
  if (preview::isActive()) {
    const preview::PreviewResult result = preview::restart();
    message += result.ok ? " Preview restarted." : " " + result.message;
  }
  return {true, message};
}

Result editScatter(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select a scatter layer track."};
  }
  if (!isScatterLayer(track)) {
    return {false, "Sprout: the selected track is not a scatter layer."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  const char* keys[] = {
      metadata::kScatterRateKey,       metadata::kScatterRateRandomKey,
      metadata::kScatterMaxCountKey,   metadata::kScatterMaxConcurrentKey,
      metadata::kScatterPanSpreadKey,  metadata::kScatterGainRandomKey,
      metadata::kScatterPitchRandomKey, metadata::kScatterCooldownKey,
      metadata::kScatterAvoidRepeatKey,
  };
  const char* captions[] = {
      "Spawn rate per second", "Rate random (0..1)", "Max count (0 = unlimited)",
      "Max concurrent",        "Pan spread (0..1)",  "Gain random dB",
      "Pitch random semitones", "Cooldown seconds",  "Avoid repeat (yes/no)",
  };
  const char* defaults[] = {"4", "0.25", "0", "8", "0.5", "0", "0", "0", "yes"};

  std::ostringstream captionText;
  std::ostringstream valueText;
  for (std::size_t index = 0; index < 9; index += 1) {
    if (index > 0) {
      captionText << ',';
      valueText << ',';
    }
    captionText << captions[index];
    std::string value = trackString(track, keys[index]);
    if (index == 8) value = (value.empty() || isYes(value)) ? "yes" : "no";
    valueText << (value.empty() ? defaults[index] : value);
  }

  char buffer[2048] = {};
  std::snprintf(buffer, sizeof(buffer), "%s", valueText.str().c_str());
  if (!GetUserInputs("Sprout: Scatter properties", 9, captionText.str().c_str(),
                     buffer, static_cast<int>(sizeof(buffer)))) {
    return {true, "Sprout: scatter properties unchanged."};
  }

  const std::vector<std::string> fields = splitCsv(buffer);
  if (fields.size() < 9) {
    return {false, "Sprout: the scatter dialog returned an unexpected value."};
  }

  const double rate = parseNumber(fields[0], 4);
  const double rateRandom = parseNumber(fields[1], 0.25);
  const double maxCount = parseNumber(fields[2], 0);
  const double maxConcurrent = parseNumber(fields[3], 8);
  const double panSpread = parseNumber(fields[4], 0.5);
  const double gainRandom = parseNumber(fields[5], 0);
  const double pitchRandom = parseNumber(fields[6], 0);
  const double cooldown = parseNumber(fields[7], 0);

  if (rate < 0 || rateRandom < 0 || rateRandom > 1 || maxCount < 0 ||
      maxConcurrent < 0 || panSpread < 0 || panSpread > 1 || gainRandom < 0 ||
      pitchRandom < 0 || cooldown < 0) {
    return {false, "Sprout: scatter values are outside their allowed ranges."};
  }

  const std::string values[] = {
      formatNumber(rate),      formatNumber(rateRandom), formatNumber(maxCount),
      formatNumber(maxConcurrent), formatNumber(panSpread), formatNumber(gainRandom),
      formatNumber(pitchRandom), formatNumber(cooldown),
      isYes(fields[8]) ? "1" : "0",
  };
  for (std::size_t index = 0; index < 9; index += 1) {
    setTrackString(track, keys[index], values[index]);
  }

  std::string message = "Sprout: scatter properties updated.";
  if (preview::isActive()) {
    const preview::PreviewResult result = preview::restart();
    message += result.ok ? " Preview restarted." : " " + result.message;
  }
  return {true, message};
}

}  // namespace sprout::inspector

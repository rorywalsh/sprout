#include "authoring.h"

#include <string>
#include <vector>

#include "layout/layout.h"
#include "metadata/metadata.h"
#include "reaper_api.h"

namespace sprout::authoring {
namespace {

std::string extensionKey(const char* key) { return std::string("P_EXT:") + key; }

const std::string kBankIdKey = extensionKey(metadata::kBankIdKey);
const std::string kBankNameKey = extensionKey(metadata::kBankNameKey);
const std::string kEventIdKey = extensionKey(metadata::kEventIdKey);
const std::string kEventTypeKey = extensionKey(metadata::kEventTypeKey);

bool hasCoreApi() {
  return CountTracks != nullptr && GetTrack != nullptr && InsertTrackAtIndex != nullptr &&
         SetMediaTrackInfo_Value != nullptr && GetMediaTrackInfo_Value != nullptr &&
         GetSetMediaTrackInfo_String != nullptr;
}

std::string readString(MediaTrack* track, const std::string& key) {
  char buffer[512] = {};
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  if (!GetSetMediaTrackInfo_String(track, key.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

void writeString(MediaTrack* track, const std::string& key, const std::string& value) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return;
  GetSetMediaTrackInfo_String(track, key.c_str(), const_cast<char*>(value.c_str()), true);
}

std::vector<int> readDeltas(int count) {
  std::vector<int> deltas(static_cast<std::size_t>(count), 0);
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;
    deltas[static_cast<std::size_t>(index)] =
        static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
  }
  return deltas;
}

void setDelta(MediaTrack* track, int delta) {
  if (track == nullptr || SetMediaTrackInfo_Value == nullptr) return;
  SetMediaTrackInfo_Value(track, "I_FOLDERDEPTH", static_cast<double>(delta));
}

std::vector<int> depthsOf(const std::vector<int>& deltas) {
  std::vector<int> depths(deltas.size(), 0);
  int depth = 0;
  for (std::size_t index = 0; index < deltas.size(); index += 1) {
    depths[index] = depth;
    depth += deltas[index];
    if (depth < 0) depth = 0;
  }
  return depths;
}

int subtreeEnd(const std::vector<int>& depths, int start) {
  int end = start;
  for (std::size_t index = static_cast<std::size_t>(start + 1); index < depths.size(); index += 1) {
    if (depths[index] == 0) break;
    end = static_cast<int>(index);
  }
  return end;
}

void adjustLastTrackDepth(int count, int targetDepth) {
  if (count <= 0) return;
  const std::vector<int> deltas = readDeltas(count);
  const int adjustment = layout::folderDepthAdjustment(deltas, targetDepth);
  if (adjustment == 0) return;

  MediaTrack* last = GetTrack(nullptr, count - 1);
  const int current = deltas.back();
  setDelta(last, current + adjustment);
}

void applyColor(MediaTrack* track, int red, int green, int blue) {
  if (track == nullptr || SetTrackColor == nullptr || ColorToNative == nullptr) return;
  SetTrackColor(track, ColorToNative(red, green, blue) | 0x1000000);
}

void focus(MediaTrack* track) {
  if (SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(track);
  if (SetEditCurPos != nullptr) SetEditCurPos(0.0, true, false);
  if (UpdateArrange != nullptr) UpdateArrange();
}

int bankCount() {
  const int count = CountTracks(nullptr);
  const std::vector<int> deltas = readDeltas(count);
  const std::vector<int> depths = depthsOf(deltas);
  int banks = 0;

  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr || depths[static_cast<std::size_t>(index)] != 0) continue;
    if (!readString(track, kBankIdKey).empty()) banks += 1;
  }

  return banks;
}

int eventCountInBank(int start, int end) {
  int events = 0;
  for (int index = start + 1; index <= end; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track != nullptr && !readString(track, kEventIdKey).empty()) events += 1;
  }
  return events;
}

int selectedTrackIndex(int count) {
  if (GetSelectedTrack == nullptr) return -1;
  MediaTrack* selected = GetSelectedTrack(nullptr, 0);
  if (selected == nullptr) return -1;

  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == selected) return index;
  }
  return -1;
}

/** Last top-level bank folder, or the bank containing the selection. */
int targetBankIndex(int count, const std::vector<int>& depths, int selected) {
  int lastBank = -1;
  int selectedBank = -1;

  for (int index = 0; index < count; index += 1) {
    if (depths[static_cast<std::size_t>(index)] != 0) continue;
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr || readString(track, kBankIdKey).empty()) continue;

    lastBank = index;
    if (selected >= index && selected <= subtreeEnd(depths, index)) selectedBank = index;
  }

  return selectedBank >= 0 ? selectedBank : lastBank;
}

}  // namespace

CreationResult createBank() {
  if (!hasCoreApi()) {
    return {false, "Sprout: this REAPER build is missing track creation APIs."};
  }

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  const int count = CountTracks(nullptr);
  adjustLastTrackDepth(count, 0);

  const int index = CountTracks(nullptr);
  InsertTrackAtIndex(index, true);
  MediaTrack* track = GetTrack(nullptr, index);
  if (track == nullptr) {
    if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: create bank", -1);
    return {false, "Sprout: could not create the bank track."};
  }

  const int number = bankCount() + 1;
  const std::string name = "Bank " + std::to_string(number);
  const std::string id = layout::newUuidV7();

  setDelta(track, 1);
  writeString(track, "P_NAME", name);
  writeString(track, kBankIdKey, id);
  writeString(track, kBankNameKey, name);
  applyColor(track, 107, 114, 128);
  focus(track);

  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: create bank", -1);

  return {true, "Sprout: created bank \"" + name + "\" [" + id + "]."};
}

CreationResult createEvent(const std::string& type) {
  if (type != "action" && type != "timeline") {
    return {false, "Sprout: event type must be action or timeline."};
  }
  if (!hasCoreApi()) {
    return {false, "Sprout: this REAPER build is missing track creation APIs."};
  }

  const int count = CountTracks(nullptr);
  const std::vector<int> deltas = readDeltas(count);
  const std::vector<int> depths = depthsOf(deltas);
  const int selected = selectedTrackIndex(count);
  const int bank = targetBankIndex(count, depths, selected);

  if (bank < 0) {
    return {false, "Sprout: create a bank first (Sprout: Create bank)."};
  }

  const int end = subtreeEnd(depths, bank);
  if (end != count - 1) {
    return {false,
            "Sprout: new events can only be appended to the last bank. Create a new bank at "
            "the end, or move this bank last."};
  }

  MediaTrack* bankTrack = GetTrack(nullptr, bank);
  if (bankTrack == nullptr) {
    return {false, "Sprout: could not read the target bank."};
  }

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  // Keep the bank open (depth 1) while closing any open event/group inside it.
  adjustLastTrackDepth(count, 1);

  const int index = CountTracks(nullptr);
  InsertTrackAtIndex(index, true);
  MediaTrack* track = GetTrack(nullptr, index);
  if (track == nullptr) {
    if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: create event", -1);
    return {false, "Sprout: could not create the event track."};
  }

  const int number = eventCountInBank(bank, index) + 1;
  const std::string name = (type == "action" ? "Action " : "Timeline ") + std::to_string(number);
  const std::string id = layout::newUuidV7();

  setDelta(track, 1);
  writeString(track, "P_NAME", name);
  writeString(track, kEventIdKey, id);
  writeString(track, kEventTypeKey, type);
  if (type == "action") {
    applyColor(track, 245, 158, 11);
  } else {
    applyColor(track, 20, 184, 166);
  }
  focus(track);

  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: create event", -1);

  return {true, "Sprout: created " + type + " event \"" + name + "\" [" + id + "]."};
}

}  // namespace sprout::authoring

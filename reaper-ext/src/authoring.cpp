#include "authoring.h"

#include <string>
#include <vector>

#include "layout/layout.h"
#include "metadata/metadata.h"
#include "reaper_api.h"
#include "reaper_regions.h"
#include "sprout_palette.h"

namespace sprout::authoring {
namespace {

std::string extensionKey(const char* key) { return std::string("P_EXT:") + key; }

const std::string kBankIdKey = extensionKey(metadata::kBankIdKey);
const std::string kBankNameKey = extensionKey(metadata::kBankNameKey);
const std::string kEventIdKey = extensionKey(metadata::kEventIdKey);
const std::string kEventTypeKey = extensionKey(metadata::kEventTypeKey);
const std::string kEventSlugKey = extensionKey(metadata::kEventSlugKey);
const std::string kLayerIdKey = extensionKey(metadata::kLayerIdKey);
const std::string kLayerSlugKey = extensionKey(metadata::kLayerSlugKey);
const std::string kGroupIdKey = extensionKey(metadata::kGroupIdKey);
const std::string kVariationIdKey = extensionKey(metadata::kVariationIdKey);
const std::string kVariationSlugKey = extensionKey(metadata::kVariationSlugKey);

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

/** Last track inside the subtree rooted at `start`, stopping at its own depth. */
int subtreeEndAtDepth(const std::vector<int>& depths, int start) {
  const int depth = depths[static_cast<std::size_t>(start)];
  int end = start;
  for (std::size_t index = static_cast<std::size_t>(start + 1); index < depths.size();
       index += 1) {
    if (depths[index] <= depth) break;
    end = static_cast<int>(index);
  }
  return end;
}

std::string itemExtensionString(MediaItem* item, const std::string& key) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return {};
  char buffer[1024] = {};
  if (!GetSetMediaItemInfo_String(item, key.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

void writeItemString(MediaItem* item, const std::string& key, const std::string& value) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return;
  GetSetMediaItemInfo_String(item, key.c_str(), const_cast<char*>(value.c_str()), true);
}

std::string takeName(MediaItem* item) {
  if (item == nullptr || GetActiveTake == nullptr ||
      GetSetMediaItemTakeInfo_String == nullptr) {
    return {};
  }
  MediaItem_Take* take = GetActiveTake(item);
  if (take == nullptr) return {};
  char buffer[1024] = {};
  if (!GetSetMediaItemTakeInfo_String(take, "P_NAME", buffer, false)) return {};
  return std::string(buffer);
}

std::string takeSourcePath(MediaItem* item) {
  if (item == nullptr || GetActiveTake == nullptr ||
      GetMediaItemTake_Source == nullptr || GetMediaSourceFileName == nullptr) {
    return {};
  }
  MediaItem_Take* take = GetActiveTake(item);
  if (take == nullptr) return {};
  PCM_source* source = GetMediaItemTake_Source(take);
  if (source == nullptr) return {};
  char buffer[2048] = {};
  GetMediaSourceFileName(source, buffer, static_cast<int>(sizeof(buffer)));
  return std::string(buffer);
}

std::string sourceBaseName(const std::string& path) {
  const std::size_t separator = path.find_last_of("\\/");
  std::string name = separator == std::string::npos ? path : path.substr(separator + 1);
  const std::size_t extension = name.find_last_of('.');
  if (extension != std::string::npos && extension > 0) name.resize(extension);
  return name;
}

std::string boundedSlug(const std::string& name,
                        const std::vector<std::string>& existing) {
  std::string root = layout::slugify(name.empty() ? "item" : name);
  if (root.size() > 60) {
    root.resize(60);
    while (!root.empty() && root.back() == '-') root.pop_back();
  }
  if (root.empty()) root = "item";
  return layout::uniqueSlug(root, existing);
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

// ---------------------------------------------------------------------------
// Segment authoring (T069)
// ---------------------------------------------------------------------------

struct RegionRef {
  std::string guid;
  std::string name;
  double start = 0;
  double end = 0;
  bool selected = false;
};

struct TargetEvent {
  MediaTrack* track = nullptr;
  std::string name;
  std::string error;
};

bool hasRegionApi() {
  return regions::available() && GetCursorPosition != nullptr;
}

std::vector<RegionRef> allRegions() {
  std::vector<RegionRef> regions;
  if (!hasRegionApi()) return regions;

  for (const auto& info : sprout::regions::listRegions()) {
    RegionRef region;
    region.guid = metadata::normaliseRegionGuid(info.guid);
    region.name = info.name;
    region.start = info.start;
    region.end = info.end;
    region.selected = info.selected;
    if (!region.guid.empty()) regions.push_back(region);
  }

  return regions;
}

std::vector<RegionRef> chosenRegions(const std::vector<RegionRef>& regions) {
  std::vector<RegionRef> chosen;
  for (const auto& region : regions) {
    if (region.selected) chosen.push_back(region);
  }
  if (!chosen.empty()) return chosen;

  const double cursor = GetCursorPosition();
  for (const auto& region : regions) {
    if (cursor >= region.start && cursor < region.end) {
      chosen.push_back(region);
      break;
    }
  }
  return chosen;
}

std::string segmentIdKey(const std::string& guid) {
  return metadata::regionScopedKey(metadata::kSegmentIdKey, guid);
}

std::string segmentLoopKey(const std::string& guid) {
  return metadata::regionScopedKey(metadata::kSegmentLoopKey, guid);
}

void deleteString(MediaTrack* track, const std::string& key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return;
  GetSetMediaTrackInfo_String(track, key.c_str(), const_cast<char*>(""), true);
}

int enclosingEventIndex(int count, const std::vector<int>& depths, int selected) {
  int candidate = -1;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr || readString(track, kEventIdKey).empty()) continue;
    if (selected >= index && selected <= subtreeEnd(depths, index)) candidate = index;
  }
  return candidate;
}

int lastTimelineEventIndex(int count) {
  int candidate = -1;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr || readString(track, kEventIdKey).empty()) continue;
    if (readString(track, kEventTypeKey) == "timeline") candidate = index;
  }
  return candidate;
}

TargetEvent targetTimelineEvent() {
  TargetEvent target;
  if (!hasRegionApi()) {
    target.error = "this REAPER build has no region APIs.";
    return target;
  }

  const int count = CountTracks(nullptr);
  const std::vector<int> depths = depthsOf(readDeltas(count));
  const int selected = selectedTrackIndex(count);
  int index = selected >= 0 ? enclosingEventIndex(count, depths, selected) : -1;
  if (index < 0) index = lastTimelineEventIndex(count);

  if (index < 0) {
    target.error = "select a track inside a timeline event.";
    return target;
  }

  MediaTrack* track = GetTrack(nullptr, index);
  if (track == nullptr) {
    target.error = "could not read the timeline event track.";
    return target;
  }
  if (readString(track, kEventTypeKey) != "timeline") {
    target.error = "\"" + readString(track, "P_NAME") +
                   "\" is not a timeline event.";
    return target;
  }

  target.track = track;
  target.name = readString(track, "P_NAME");
  return target;
}

/** Earliest segment already assigned to the event, or empty. */
std::string earliestAssignedSegment(MediaTrack* track,
                                    const std::vector<RegionRef>& regions) {
  const RegionRef* earliest = nullptr;
  std::string earliestId;

  for (const auto& region : regions) {
    const std::string id = readString(track, segmentIdKey(region.guid));
    if (id.empty()) continue;
    if (earliest == nullptr || region.start < earliest->start) {
      earliest = &region;
      earliestId = id;
    }
  }
  return earliestId;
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
  applyColor(track, palette::trackColours().bank.r,
             palette::trackColours().bank.g, palette::trackColours().bank.b);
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
  // Event type is shown by the workspace picker, so every event uses the same
  // accent instead of a per-type colour.
  applyColor(track, palette::trackColours().event.r,
             palette::trackColours().event.g, palette::trackColours().event.b);
  focus(track);

  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: create event", -1);

  return {true, "Sprout: created " + type + " event \"" + name + "\" [" + id + "]."};
}

CreationResult assignSegments() {
  if (!hasCoreApi()) {
    return {false, "Sprout: this REAPER build is missing track APIs."};
  }

  const TargetEvent target = targetTimelineEvent();
  if (target.track == nullptr) return {false, "Sprout: " + target.error};

  const std::vector<RegionRef> regions = allRegions();
  if (regions.empty()) {
    return {false, "Sprout: the project has no regions. Draw a region for each segment."};
  }

  const std::vector<RegionRef> chosen = chosenRegions(regions);
  if (chosen.empty()) {
    return {false,
            "Sprout: select a region, or put the edit cursor inside one, to assign it."};
  }

  std::vector<std::string> existing;
  for (const auto& region : regions) {
    const std::string id = readString(target.track, segmentIdKey(region.guid));
    if (!id.empty()) existing.push_back(id);
  }

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  int assigned = 0;
  int already = 0;

  for (const auto& region : chosen) {
    std::string id = readString(target.track, segmentIdKey(region.guid));
    if (id.empty()) {
      const std::string base =
          layout::slugify(region.name.empty() ? "segment" : region.name);
      id = layout::uniqueSlug(base, existing);
      existing.push_back(id);
      writeString(target.track, segmentIdKey(region.guid), id);
      assigned += 1;
    } else {
      already += 1;
    }

    if (readString(target.track, segmentLoopKey(region.guid)).empty()) {
      writeString(target.track, segmentLoopKey(region.guid), "0");
    }
  }

  std::string startNote;
  if (readString(target.track, metadata::kStartSegmentKey).empty()) {
    const std::string first = earliestAssignedSegment(target.track, regions);
    if (!first.empty()) {
      writeString(target.track, metadata::kStartSegmentKey, first);
      startNote = "; start segment set to \"" + first + "\"";
    }
  }

  if (UpdateArrange != nullptr) UpdateArrange();
  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: assign segments", -1);

  std::string message =
      "Sprout: assigned " + std::to_string(assigned) + " region(s) to \"" +
      target.name + "\"";
  if (already > 0) message += " (" + std::to_string(already) + " already assigned)";
  message += startNote + ".";
  return {true, message};
}

CreationResult toggleSegmentLoop() {
  if (!hasCoreApi()) {
    return {false, "Sprout: this REAPER build is missing track APIs."};
  }

  const TargetEvent target = targetTimelineEvent();
  if (target.track == nullptr) return {false, "Sprout: " + target.error};

  const std::vector<RegionRef> regions = allRegions();
  const std::vector<RegionRef> chosen = chosenRegions(regions);
  if (chosen.empty()) {
    return {false, "Sprout: select a region, or put the edit cursor inside one."};
  }

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  int toggled = 0;
  int skipped = 0;

  for (const auto& region : chosen) {
    if (readString(target.track, segmentIdKey(region.guid)).empty()) {
      skipped += 1;
      continue;
    }

    const std::string loop = readString(target.track, segmentLoopKey(region.guid));
    writeString(target.track, segmentLoopKey(region.guid), loop == "1" ? "0" : "1");
    toggled += 1;
  }

  if (UpdateArrange != nullptr) UpdateArrange();
  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: toggle segment loop", -1);

  if (toggled == 0) {
    return {false, "Sprout: assign the selected region as a segment first."};
  }

  std::string message = "Sprout: toggled loop on " + std::to_string(toggled) +
                        " segment(s)";
  if (skipped > 0) {
    message += " (" + std::to_string(skipped) + " unassigned region(s) skipped)";
  }
  message += ".";
  return {true, message};
}

CreationResult setStartSegment() {
  if (!hasCoreApi()) {
    return {false, "Sprout: this REAPER build is missing track APIs."};
  }

  const TargetEvent target = targetTimelineEvent();
  if (target.track == nullptr) return {false, "Sprout: " + target.error};

  const std::vector<RegionRef> regions = allRegions();
  const std::vector<RegionRef> chosen = chosenRegions(regions);
  if (chosen.size() != 1) {
    return {false, "Sprout: select exactly one region to use as the start segment."};
  }

  const std::string id = readString(target.track, segmentIdKey(chosen.front().guid));
  if (id.empty()) {
    return {false, "Sprout: assign the selected region as a segment first."};
  }

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();
  writeString(target.track, metadata::kStartSegmentKey, id);
  if (UpdateArrange != nullptr) UpdateArrange();
  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: set start segment", -1);

  return {true, "Sprout: start segment for \"" + target.name + "\" is now \"" + id +
                    "\"."};
}

CreationResult clearSegments() {
  if (!hasCoreApi()) {
    return {false, "Sprout: this REAPER build is missing track APIs."};
  }

  const TargetEvent target = targetTimelineEvent();
  if (target.track == nullptr) return {false, "Sprout: " + target.error};

  const std::vector<RegionRef> regions = allRegions();
  const std::vector<RegionRef> chosen = chosenRegions(regions);
  if (chosen.empty()) {
    return {false, "Sprout: select a region, or put the edit cursor inside one."};
  }

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  const std::string start = readString(target.track, metadata::kStartSegmentKey);
  int cleared = 0;
  bool clearedStart = false;

  for (const auto& region : chosen) {
    const std::string id = readString(target.track, segmentIdKey(region.guid));
    const std::string loop = readString(target.track, segmentLoopKey(region.guid));
    if (id.empty() && loop.empty()) continue;

    deleteString(target.track, segmentIdKey(region.guid));
    deleteString(target.track, segmentLoopKey(region.guid));
    cleared += 1;

    if (!id.empty() && id == start) {
      deleteString(target.track, metadata::kStartSegmentKey);
      clearedStart = true;
    }
  }

  if (UpdateArrange != nullptr) UpdateArrange();
  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: clear segments", -1);

  if (cleared == 0) {
    return {true, "Sprout: the selected region had no segment metadata."};
  }

  std::string message = "Sprout: cleared " + std::to_string(cleared) +
                        " segment(s) from \"" + target.name + "\"";
  if (clearedStart) message += "; the start segment was cleared, so set a new one";
  message += ".";
  return {true, message};
}

CreationResult applyPaletteColours() {
  if (!hasCoreApi() || SetTrackColor == nullptr || ColorToNative == nullptr) {
    return {false, "Sprout: this REAPER build is missing the track colour APIs."};
  }

  const int count = CountTracks(nullptr);
  const std::vector<int> depths = depthsOf(readDeltas(count));
  const palette::TrackColours colours = palette::trackColours();
  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  int banks = 0;
  int events = 0;
  int layers = 0;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;

    const bool folder = GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH") > 0;
    if (!readString(track, kBankIdKey).empty()) {
      applyColor(track, colours.bank.r, colours.bank.g, colours.bank.b);
      banks += 1;
    } else if (!readString(track, kEventIdKey).empty()) {
      applyColor(track, colours.event.r, colours.event.g, colours.event.b);
      events += 1;
    } else if (!folder && depths[static_cast<std::size_t>(index)] >= 2) {
      applyColor(track, colours.layer.r, colours.layer.g, colours.layer.b);
      layers += 1;
    }
  }

  if (UpdateArrange != nullptr) UpdateArrange();
  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: apply palette colours", -1);

  return {true, "Sprout: applied the palette to " + std::to_string(banks) +
                    " bank(s), " + std::to_string(events) + " event(s) and " +
                    std::to_string(layers) + " layer(s)."};
}

CreationResult prepareStableIds() {
  if (!hasCoreApi() || GetSetMediaItemInfo_String == nullptr) {
    return {false, "Sprout: this REAPER build is missing item metadata APIs."};
  }

  const int count = CountTracks(nullptr);
  const std::vector<int> depths = depthsOf(readDeltas(count));

  if (Undo_BeginBlock != nullptr) Undo_BeginBlock();

  int bankIds = 0;
  int bankNames = 0;
  int eventIds = 0;
  int eventTypes = 0;
  int eventSlugs = 0;
  int layerIds = 0;
  int layerSlugs = 0;
  int groupIds = 0;
  int variationIds = 0;
  int variationSlugs = 0;

  for (int bankIndex = 0; bankIndex < count; bankIndex += 1) {
    if (depths[static_cast<std::size_t>(bankIndex)] != 0) continue;
    MediaTrack* bankTrack = GetTrack(nullptr, bankIndex);
    if (bankTrack == nullptr) continue;

    const bool bankFolder =
        GetMediaTrackInfo_Value(bankTrack, "I_FOLDERDEPTH") > 0;
    if (!bankFolder && readString(bankTrack, kBankIdKey).empty()) continue;
    // A top-level event with no bank is orphaned; layout validation reports it.
    if (readString(bankTrack, kEventIdKey).size() > 0 &&
        readString(bankTrack, kBankIdKey).empty()) {
      continue;
    }

    if (readString(bankTrack, kBankIdKey).empty()) {
      writeString(bankTrack, kBankIdKey, layout::newUuidV7());
      bankIds += 1;
    }
    if (readString(bankTrack, kBankNameKey).empty()) {
      const std::string trackName = readString(bankTrack, "P_NAME");
      if (!trackName.empty()) {
        writeString(bankTrack, kBankNameKey, trackName);
        bankNames += 1;
      }
    }

    const int bankEnd = subtreeEndAtDepth(depths, bankIndex);
    std::vector<std::string> eventSlugsUsed;

    for (int eventIndex = bankIndex + 1; eventIndex <= bankEnd; eventIndex += 1) {
      if (depths[static_cast<std::size_t>(eventIndex)] != 1) continue;
      MediaTrack* eventTrack = GetTrack(nullptr, eventIndex);
      if (eventTrack == nullptr) continue;

      const bool eventFolder =
          GetMediaTrackInfo_Value(eventTrack, "I_FOLDERDEPTH") > 0;
      if (!eventFolder && readString(eventTrack, kEventIdKey).empty()) continue;

      if (readString(eventTrack, kEventIdKey).empty()) {
        writeString(eventTrack, kEventIdKey, layout::newUuidV7());
        eventIds += 1;
      }
      if (readString(eventTrack, kEventTypeKey).empty()) {
        const bool hasStartSegment =
            !readString(eventTrack, extensionKey(metadata::kStartSegmentKey)).empty();
        writeString(eventTrack, kEventTypeKey, hasStartSegment ? "timeline" : "action");
        eventTypes += 1;
      }

      const int eventEnd = subtreeEndAtDepth(depths, eventIndex);
      const std::string eventName = readString(eventTrack, "P_NAME");

      std::string eventSlug = readString(eventTrack, kEventSlugKey);
      // A stored value that is not a valid slug cannot be exported, so repair it
      // from the event name rather than leaving the project blocked.
      if (eventSlug.empty() || !metadata::isValidSlug(eventSlug)) {
        eventSlug = boundedSlug(eventName, eventSlugsUsed);
        writeString(eventTrack, kEventSlugKey, eventSlug);
        eventSlugs += 1;
      }
      eventSlugsUsed.push_back(eventSlug);

      std::vector<std::string> layerSlugsUsed;

      for (int layerIndex = eventIndex + 1; layerIndex <= eventEnd; layerIndex += 1) {
        if (depths[static_cast<std::size_t>(layerIndex)] < 2) continue;

        MediaTrack* layerTrack = GetTrack(nullptr, layerIndex);
        if (layerTrack == nullptr) continue;
        if (!readString(layerTrack, kEventIdKey).empty()) continue;
        if (GetMediaTrackInfo_Value(layerTrack, "I_FOLDERDEPTH") > 0) {
          // A depth-2 folder is a group. Nested groups are not exported, so only
          // the outermost group needs a stable id for `layer.groupId`.
          if (depths[static_cast<std::size_t>(layerIndex)] == 2 &&
              readString(layerTrack, kGroupIdKey).empty()) {
            writeString(layerTrack, kGroupIdKey, layout::newUuidV7());
            groupIds += 1;
          }
          continue;
        }

        std::string layerId = readString(layerTrack, kLayerIdKey);
        if (layerId.empty()) {
          layerId = layout::newUuidV7();
          writeString(layerTrack, kLayerIdKey, layerId);
          applyColor(layerTrack, palette::trackColours().layer.r,
                     palette::trackColours().layer.g,
                     palette::trackColours().layer.b);
          layerIds += 1;
        }

        const std::string layerName = readString(layerTrack, "P_NAME");
        std::string layerSlug = readString(layerTrack, kLayerSlugKey);
        if (layerSlug.empty() || !metadata::isValidSlug(layerSlug)) {
          layerSlug = boundedSlug(layerName, layerSlugsUsed);
          writeString(layerTrack, kLayerSlugKey, layerSlug);
          layerSlugs += 1;
        }
        layerSlugsUsed.push_back(layerSlug);

        std::vector<std::string> variationSlugsUsed;
        const int itemCount = CountTrackMediaItems(layerTrack);

        for (int itemIndex = 0; itemIndex < itemCount; itemIndex += 1) {
          MediaItem* item = GetTrackMediaItem(layerTrack, itemIndex);
          if (item == nullptr) continue;

          std::string variationId = itemExtensionString(item, kVariationIdKey);
          if (variationId.empty()) {
            variationId = layout::newUuidV7();
            writeItemString(item, kVariationIdKey, variationId);
            variationIds += 1;
          }

          std::string variationSlug = itemExtensionString(item, kVariationSlugKey);
          if (variationSlug.empty() || !metadata::isValidSlug(variationSlug)) {
            std::string name = takeName(item);
            if (name.empty()) name = sourceBaseName(takeSourcePath(item));
            if (name.empty()) name = "variation";

            variationSlug = boundedSlug(name, variationSlugsUsed);
            writeItemString(item, kVariationSlugKey, variationSlug);
            variationSlugs += 1;
          }
          variationSlugsUsed.push_back(variationSlug);
        }
      }

      eventIndex = eventEnd;
    }

    bankIndex = bankEnd;
  }

  if (UpdateArrange != nullptr) UpdateArrange();
  if (Undo_EndBlock != nullptr) Undo_EndBlock("Sprout: prepare stable IDs", -1);

  std::string message =
      "Sprout: prepared stable IDs (banks +" + std::to_string(bankIds) + " id, +" +
      std::to_string(bankNames) + " name; events +" + std::to_string(eventIds) +
      " id, +" + std::to_string(eventTypes) + " type, +" +
      std::to_string(eventSlugs) + " slug; layers +" + std::to_string(layerIds) +
      " id, +" + std::to_string(layerSlugs) + " slug; groups +" +
      std::to_string(groupIds) + " id; variations +" + std::to_string(variationIds) +
      " id, +" + std::to_string(variationSlugs) + " slug).";
  return {true, message};
}

}  // namespace sprout::authoring

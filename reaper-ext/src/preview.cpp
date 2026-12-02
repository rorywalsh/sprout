#include "preview.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include "layout/layout.h"
#include "preview/plan.h"
#include "reaper_api.h"
#include "reaper_layout.h"
#include "reaper_regions.h"

namespace sprout::preview {
namespace {

struct SavedMute {
  MediaTrack* track = nullptr;
  bool mute = false;
};

struct PreviewSession {
  bool active = false;
  MediaTrack* eventTrack = nullptr;
  std::string eventId;
  std::vector<SavedMute> mutes;
  double loopStart = 0;
  double loopEnd = 0;
  bool hasLoop = false;
  int repeat = 0;
  double cursor = 0;
  int playState = 0;
  bool startedPlayback = false;

  bool hasSegment = false;
  double segmentStart = 0;
  double segmentEnd = 0;
};

PreviewSession g_session;

std::string extensionString(MediaTrack* track, const char* key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[512] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

std::string trackName(MediaTrack* track) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[512] = {};
  if (!GetSetMediaTrackInfo_String(track, "P_NAME", buffer, false)) return {};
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

int selectedTrackIndex(int count) {
  if (GetSelectedTrack == nullptr) return -1;
  MediaTrack* selected = GetSelectedTrack(nullptr, 0);
  if (selected == nullptr) return -1;
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == selected) return index;
  }
  return -1;
}

std::vector<TrackScope> buildScopes(int count, const std::vector<int>& depths) {
  std::vector<TrackScope> scopes(static_cast<std::size_t>(count));
  int currentEvent = -1;
  int nextEvent = 0;

  for (int index = 0; index < count; index += 1) {
    if (depths[static_cast<std::size_t>(index)] == 0) {
      currentEvent = -1;
      continue;
    }

    if (depths[static_cast<std::size_t>(index)] == 1) {
      MediaTrack* track = GetTrack(nullptr, index);
      const std::string id = extensionString(track, "SPROUT_EVENT_ID");
      const bool folder =
          track != nullptr && GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH") > 0;
      if (!folder && id.empty()) {
        currentEvent = -1;
        continue;
      }
      currentEvent = nextEvent;
      nextEvent += 1;
      scopes[static_cast<std::size_t>(index)] = {currentEvent, true};
      continue;
    }

    if (currentEvent >= 0) {
      scopes[static_cast<std::size_t>(index)] = {currentEvent, false};
    }
  }

  return scopes;
}

void setLoop(double start, double end) {
  double loopStart = start;
  double loopEnd = end;
  if (GetSet_LoopTimeRange != nullptr) {
    GetSet_LoopTimeRange(true, true, &loopStart, &loopEnd, false);
  }
  if (GetSetRepeat != nullptr) GetSetRepeat(1);
  if (SetEditCurPos != nullptr) SetEditCurPos(start, true, true);
}

void restoreProjectState() {
  for (auto iterator = g_session.mutes.rbegin(); iterator != g_session.mutes.rend();
       ++iterator) {
    if (SetMediaTrackInfo_Value != nullptr && iterator->track != nullptr) {
      SetMediaTrackInfo_Value(iterator->track, "B_MUTE", iterator->mute ? 1.0 : 0.0);
    }
  }
  g_session.mutes.clear();

  if (g_session.hasLoop && GetSet_LoopTimeRange != nullptr) {
    double start = g_session.loopStart;
    double end = g_session.loopEnd;
    GetSet_LoopTimeRange(true, true, &start, &end, false);
  }
  if (GetSetRepeat != nullptr) GetSetRepeat(g_session.repeat);
  if (SetEditCurPos != nullptr) SetEditCurPos(g_session.cursor, true, false);
  if (UpdateArrange != nullptr) UpdateArrange();
}

const layout::LayoutEvent* findEvent(const layout::ProjectLayout& layout,
                                     const std::string& eventId) {
  for (const auto& bank : layout.banks) {
    for (const auto& event : bank.events) {
      if (event.id == eventId) return &event;
    }
  }
  return nullptr;
}

const layout::LayoutEvent* findEventByTrackIndex(
    const layout::ProjectLayout& layout, int trackIndex) {
  for (const auto& bank : layout.banks) {
    for (const auto& event : bank.events) {
      if (event.trackIndex == trackIndex) return &event;
    }
  }
  return nullptr;
}

double eventContentEnd(const layout::LayoutEvent& event) {
  double end = 0;
  const auto visit = [&end](const layout::LayoutLayer& layer) {
    for (const auto& variation : layer.variations) {
      const double length = variation.length > 0 ? variation.length : variation.sourceLength;
      end = std::max(end, variation.position + length);
    }
  };
  for (const auto& layer : event.layers) visit(layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) visit(layer);
  }
  return end;
}

std::string formatSeconds(double value) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << value;
  return out.str();
}

}  // namespace

PreviewResult start() {
  if (CountTracks == nullptr || GetTrack == nullptr ||
      GetMediaTrackInfo_Value == nullptr || SetMediaTrackInfo_Value == nullptr ||
      GetSet_LoopTimeRange == nullptr || GetSetRepeat == nullptr ||
      GetCursorPosition == nullptr || SetEditCurPos == nullptr) {
    return {false, "Sprout: this REAPER build is missing preview APIs."};
  }

  if (g_session.active) stop();

  const int count = CountTracks(nullptr);
  const std::vector<int> depths = trackDepths(count);
  const int selected = selectedTrackIndex(count);
  if (selected < 0) {
    return {false, "Sprout: select a track inside the event to preview."};
  }

  const std::vector<TrackScope> scopes = buildScopes(count, depths);
  const int targetEvent = scopes[static_cast<std::size_t>(selected)].eventOrdinal;
  if (targetEvent < 0) {
    return {false, "Sprout: the selected track is not inside an event."};
  }

  int eventIndex = -1;
  for (int index = 0; index < count; index += 1) {
    const auto& scope = scopes[static_cast<std::size_t>(index)];
    if (scope.eventOrdinal == targetEvent && scope.eventFolder) {
      eventIndex = index;
      break;
    }
  }
  if (eventIndex < 0) {
    return {false, "Sprout: could not find the event folder."};
  }

  MediaTrack* eventTrack = GetTrack(nullptr, eventIndex);
  const std::string eventId = extensionString(eventTrack, "SPROUT_EVENT_ID");

  const layout::ProjectLayout layout = detectReaperLayout();
  const layout::LayoutEvent* event = findEventByTrackIndex(layout, eventIndex);
  if (event == nullptr && !eventId.empty()) event = findEvent(layout, eventId);

  g_session = PreviewSession{};
  g_session.eventTrack = eventTrack;
  g_session.eventId = eventId;
  g_session.hasLoop = GetSet_LoopTimeRange != nullptr;
  if (GetSet_LoopTimeRange != nullptr) {
    GetSet_LoopTimeRange(false, true, &g_session.loopStart, &g_session.loopEnd, false);
  }
  g_session.repeat = GetSetRepeat(-1);
  g_session.cursor = GetCursorPosition();
  g_session.playState = GetPlayState != nullptr ? GetPlayState() : 0;

  if (event != nullptr && !event->segments.empty()) {
    const layout::LayoutSegment* segment = &event->segments.front();
    for (const auto& candidate : event->segments) {
      if (candidate.id == event->startSegmentId) {
        segment = &candidate;
        break;
      }
    }
    g_session.hasSegment = true;
    g_session.segmentStart = segment->start;
    g_session.segmentEnd = segment->end;
  } else if (event != nullptr) {
    // Action events have no segments; loop their content span so preview is audible.
    const double contentEnd = eventContentEnd(*event);
    if (contentEnd > 0) {
      g_session.hasSegment = true;
      g_session.segmentStart = 0;
      g_session.segmentEnd = contentEnd;
    }
  }

  const IsolationPlan plan = planIsolation(scopes, targetEvent);

  const auto saveMute = [&](int index, bool mute) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) return;
    SavedMute saved;
    saved.track = track;
    saved.mute = GetMediaTrackInfo_Value(track, "B_MUTE") != 0;
    g_session.mutes.push_back(saved);
    SetMediaTrackInfo_Value(track, "B_MUTE", mute ? 1.0 : 0.0);
  };

  for (const int index : plan.mute) saveMute(index, true);
  for (const int index : plan.unmute) saveMute(index, false);

  if (g_session.hasSegment) setLoop(g_session.segmentStart, g_session.segmentEnd);
  if (g_session.playState == 0 && Main_OnCommand != nullptr) {
    Main_OnCommand(1007, 0);  // Transport: Play
    g_session.startedPlayback = true;
  }
  if (UpdateArrange != nullptr) UpdateArrange();

  g_session.active = true;

  std::string message =
      "Sprout: previewing \"" +
      (event != nullptr ? event->name : trackName(eventTrack)) + "\"; isolated " +
      std::to_string(plan.mute.size()) + " track(s) from other events";
  if (g_session.hasSegment) {
    message += "; looping " + formatSeconds(g_session.segmentStart) + "-" +
               formatSeconds(g_session.segmentEnd) + " s";
  }
  if (g_session.startedPlayback) message += "; playing";
  message += ".";
  return {true, message};
}

PreviewResult stop() {
  if (!g_session.active) {
    return {true, "Sprout: no preview is active."};
  }

  const std::size_t restored = g_session.mutes.size();
  const bool stoppedPlayback = g_session.startedPlayback;
  if (g_session.startedPlayback && Main_OnCommand != nullptr) {
    Main_OnCommand(1016, 0);  // Transport: Stop
  }
  restoreProjectState();
  g_session = PreviewSession{};
  std::string message = "Sprout: preview stopped; restored " +
                        std::to_string(restored) +
                        " mute state(s), loop and cursor";
  if (stoppedPlayback) message += "; transport stopped";
  message += ".";
  return {true, message};
}

PreviewResult jump() {
  if (!g_session.active) {
    return {false, "Sprout: start preview first."};
  }

  if (sprout::regions::available()) {
    const std::vector<sprout::regions::RegionInfo> regions =
        sprout::regions::listRegions();
    const double cursor = GetCursorPosition != nullptr ? GetCursorPosition() : 0;

    const sprout::regions::RegionInfo* target = nullptr;
    for (const auto& region : regions) {
      if (region.selected) {
        target = &region;
        break;
      }
    }
    if (target == nullptr) {
      for (const auto& region : regions) {
        if (cursor >= region.start && cursor < region.end) {
          target = &region;
          break;
        }
      }
    }

    if (target != nullptr) {
      setLoop(target->start, target->end);
      if (UpdateArrange != nullptr) UpdateArrange();
      return {true, "Sprout: preview jumped to \"" + target->name + "\"."};
    }
  }

  if (g_session.hasSegment) {
    setLoop(g_session.segmentStart, g_session.segmentEnd);
    if (UpdateArrange != nullptr) UpdateArrange();
    return {true, "Sprout: preview jumped to the start segment."};
  }

  return {false, "Sprout: select a region or place the cursor inside one."};
}

}  // namespace sprout::preview

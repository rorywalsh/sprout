#include "preview.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "layout/layout.h"
#include "model/model.h"
#include "preview/plan.h"
#include "preview/provider.h"
#include "preview/render.h"
#include "reaper_api.h"
#include "reaper_layout.h"
#include "reaper_regions.h"

namespace sprout::preview {
namespace {

struct SavedMute {
  MediaTrack* track = nullptr;
  bool mute = false;
};

struct PreviewPlaylistLayer {
  MediaTrack* track = nullptr;
  std::string layerId;
  std::string layerName;
  model::Playlist playlist;
  std::map<std::string, int> laneById;
  std::map<std::string, std::string> nameById;
  model::SelectionState state;
  std::vector<std::pair<int, double>> savedLanes;
};

struct PreviewScatterLayer {
  MediaTrack* track = nullptr;
  std::string layerId;
  std::string layerName;
  model::Scatter scatter;
  model::SelectionState state;
  std::vector<std::pair<MediaItem*, bool>> pool;
  std::vector<MediaItem*> realized;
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
  bool transportSeenPlaying = false;

  bool hasSegment = false;
  double segmentStart = 0;
  double segmentEnd = 0;

  std::vector<PreviewPlaylistLayer> playlists;
  std::vector<PreviewScatterLayer> scatters;
  std::uint32_t scatterSeed = 0;
  double scatterRateOverride = -1;
  int pass = 0;
  double lastPlayPosition = 0;
};

PreviewSession g_session;

void restoreLaneStates();
void clearScatterItems();
void restoreScatterPool();
void realiseScatter(int pass);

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
  clearScatterItems();
  restoreScatterPool();
  restoreLaneStates();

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

/** The REAPER FX names currently on a folder track (empty when unavailable). */
std::vector<std::string> folderFxNames(int trackIndex) {
  std::vector<std::string> names;
  if (trackIndex < 0 || TrackFX_GetCount == nullptr || TrackFX_GetFXName == nullptr) {
    return names;
  }
  MediaTrack* track = GetTrack(nullptr, trackIndex);
  if (track == nullptr) return names;

  const int count = TrackFX_GetCount(track);
  for (int index = 0; index < count; index += 1) {
    char buffer[512] = {};
    if (TrackFX_GetFXName(track, index, buffer, static_cast<int>(sizeof(buffer)))) {
      names.push_back(std::string(buffer));
    }
  }
  return names;
}

/** Classify the event's and its groups' preview representation against the registry. */
PreviewFxReport eventFxReport(const layout::LayoutEvent& event) {
  PreviewFxReport total;
  const auto merge = [&total](const PreviewFxReport& part) {
    total.text += part.text;
    total.present += part.present;
    total.missing += part.missing;
    total.unsupported += part.unsupported;
    total.unregistered += part.unregistered;
  };

  const std::string eventOwner = "event \"" + event.name + "\"";
  merge(classifyPreviewFx(eventOwner, event.fx, event.extFx,
                          folderFxNames(event.trackIndex)));
  for (const auto& group : event.groups) {
    const std::string groupOwner = "group \"" + group.name + "\"";
    merge(classifyPreviewFx(groupOwner, group.fx, group.extFx,
                            folderFxNames(group.trackIndex)));
  }
  return total;
}

std::string formatSeconds(double value) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(2) << value;
  return out.str();
}

std::string laneKey(int lane) {
  return "C_LANEPLAYS:" + std::to_string(lane);
}

double readLanePlay(MediaTrack* track, int lane) {
  if (track == nullptr || GetMediaTrackInfo_Value == nullptr) return 0;
  return GetMediaTrackInfo_Value(track, laneKey(lane).c_str());
}

void writeLanePlay(MediaTrack* track, int lane, double value) {
  if (track == nullptr || SetMediaTrackInfo_Value == nullptr) return;
  SetMediaTrackInfo_Value(track, laneKey(lane).c_str(), value);
}

model::PlaylistMode playlistMode(const std::string& value) {
  if (value == "shuffle") return model::PlaylistMode::Shuffle;
  if (value == "round_robin") return model::PlaylistMode::RoundRobin;
  if (value == "concurrent") return model::PlaylistMode::Concurrent;
  return model::PlaylistMode::Random;
}

void applyPlaylistPass(int pass) {
  if (g_session.playlists.empty()) return;

  const double duration = std::max(0.001, g_session.segmentEnd - g_session.segmentStart);
  const std::string eventKey =
      g_session.eventId.empty() ? "event" : g_session.eventId;

  for (auto& layer : g_session.playlists) {
    if (layer.playlist.items.empty() || layer.track == nullptr) continue;

    const double now =
        g_session.segmentStart + static_cast<double>(pass) * duration;
    model::SelectionRequest request;
    request.items = &layer.playlist.items;
    request.mode = layer.playlist.mode;
    request.avoidImmediateRepeat = layer.playlist.avoidImmediateRepeat;
    request.cooldownSec = layer.playlist.cooldownSec;
    request.now = now;

    model::Rng rng(model::hashSeed(0, eventKey, layer.layerId, pass));
    const model::SelectionResult result =
        model::selectVariations(layer.state, request, rng);
    layer.state = result.state;

    for (const auto& saved : layer.savedLanes) {
      writeLanePlay(layer.track, saved.first, 0.0);
    }

    for (const auto& pick : result.picks) {
      const auto lane = layer.laneById.find(pick.id);
      if (lane == layer.laneById.end()) continue;
      const double plays =
          layer.playlist.mode == model::PlaylistMode::Concurrent ? 2.0 : 1.0;
      writeLanePlay(layer.track, lane->second, plays);
    }

    if (ShowConsoleMsg != nullptr && !result.picks.empty()) {
      std::string message =
          "Sprout: preview pass " + std::to_string(pass + 1) + " at " +
          formatSeconds(now) + " s, layer \"" +
          (layer.layerName.empty() ? layer.layerId : layer.layerName) + "\" -> ";
      for (std::size_t index = 0; index < result.picks.size(); index += 1) {
        if (index > 0) message += ", ";
        const auto name = layer.nameById.find(result.picks[index].id);
        message += name != layer.nameById.end() ? name->second : result.picks[index].id;
      }
      if (result.cooldownOverridden) {
        message += " (cooldown override: all candidates cooling)";
      }
      ShowConsoleMsg((message + "\n").c_str());
    }
  }

  if (UpdateTimeline != nullptr) UpdateTimeline();
  if (UpdateArrange != nullptr) UpdateArrange();
}

void restoreLaneStates() {
  for (const auto& layer : g_session.playlists) {
    if (layer.track == nullptr) continue;
    for (const auto& saved : layer.savedLanes) {
      writeLanePlay(layer.track, saved.first, saved.second);
    }
  }
  if (UpdateTimeline != nullptr) UpdateTimeline();
  if (UpdateArrange != nullptr) UpdateArrange();
}

void buildPlaylists(const layout::LayoutEvent& event) {
  const auto visit = [](const layout::LayoutLayer& layer) {
    if (layer.mode != "playlist" || layer.variations.empty()) return;

    MediaTrack* track = nullptr;
    for (const auto& variation : layer.variations) {
      if (variation.item == nullptr) continue;
      track = GetMediaItem_Track(static_cast<MediaItem*>(variation.item));
      if (track != nullptr) break;
    }
    if (track == nullptr) return;

    PreviewPlaylistLayer preview;
    preview.track = track;
    preview.layerId = layer.id;
    preview.layerName = layer.name;
    preview.playlist.mode = playlistMode(layer.playlistMode);
    preview.playlist.avoidImmediateRepeat = layer.avoidImmediateRepeat;
    preview.playlist.cooldownSec = layer.playlistCooldownSec;

    std::set<int> lanes;
    for (const auto& variation : layer.variations) {
      model::PlaylistItem item;
      item.id = variation.id;
      item.audio = variation.audio;
      item.weight = variation.weight;
      item.gainDb = variation.gainDb;
      item.pitchSemitones = 0;
      if (variation.cooldownSec >= 0) item.cooldownSec = variation.cooldownSec;
      preview.playlist.items.push_back(item);
      preview.laneById[variation.id] = variation.lane;
      preview.nameById[variation.id] =
          variation.slug.empty() ? variation.name : variation.slug;
      lanes.insert(variation.lane);
    }

    const int fixedLanes = static_cast<int>(
        GetMediaTrackInfo_Value(track, "I_NUMFIXEDLANES"));
    for (int lane = 0; lane < fixedLanes; lane += 1) lanes.insert(lane);

    for (const int lane : lanes) {
      preview.savedLanes.push_back({lane, readLanePlay(track, lane)});
    }

    if (ShowConsoleMsg != nullptr) {
      std::ostringstream summary;
      summary << std::fixed << std::setprecision(2);
      summary << "Sprout: playlist \""
              << (layer.name.empty() ? layer.id : layer.name)
              << "\", layer cooldown " << formatSeconds(layer.playlistCooldownSec)
              << " s:";
      for (const auto& item : preview.playlist.items) {
        const auto name = preview.nameById.find(item.id);
        const double cooldown =
            item.cooldownSec.value_or(layer.playlistCooldownSec);
        summary << " " << (name != preview.nameById.end() ? name->second : item.id)
                << " x" << item.weight << " / " << formatSeconds(cooldown) << " s";
      }
      summary << "\n";
      ShowConsoleMsg(summary.str().c_str());
    }

    g_session.playlists.push_back(preview);
  };

  for (const auto& layer : event.layers) visit(layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) visit(layer);
  }
}

void buildScatters(const layout::LayoutEvent& event) {
  const auto visit = [](const layout::LayoutLayer& layer) {
    if (layer.mode != "scatter" || layer.variations.empty()) return;

    MediaTrack* track = nullptr;
    for (const auto& variation : layer.variations) {
      if (variation.item == nullptr) continue;
      track = GetMediaItem_Track(static_cast<MediaItem*>(variation.item));
      if (track != nullptr) break;
    }
    if (track == nullptr) return;

    PreviewScatterLayer preview;
    preview.track = track;
    preview.layerId = layer.id;
    preview.layerName = layer.name;
    preview.scatter.spawnRate = layer.scatterRate;
    preview.scatter.spawnRateRandom = layer.scatterRateRandom;
    preview.scatter.maxSpawnCount = layer.scatterMaxCount;
    preview.scatter.maxConcurrent = layer.scatterMaxConcurrent;
    preview.scatter.avoidImmediateRepeat = layer.scatterAvoidRepeat;
    preview.scatter.cooldownSec = layer.scatterCooldownSec;
    preview.scatter.panSpread = layer.scatterPanSpread;
    preview.scatter.gainRandomDb = layer.scatterGainRandomDb;
    preview.scatter.pitchRandomSemitones = layer.scatterPitchRandomSemitones;

    for (const auto& variation : layer.variations) {
      model::PlaylistItem item;
      item.id = variation.id;
      item.audio = variation.audio;
      item.weight = variation.weight;
      item.gainDb = variation.gainDb;
      item.pitchSemitones = 0;
      if (variation.cooldownSec >= 0) item.cooldownSec = variation.cooldownSec;
      preview.scatter.items.push_back(item);
    }

    const int count = CountTrackMediaItems(track);
    for (int index = 0; index < count; index += 1) {
      MediaItem* item = GetTrackMediaItem(track, index);
      if (item == nullptr) continue;
      const bool muted = GetMediaItemInfo_Value(item, "B_MUTE") != 0;
      preview.pool.push_back({item, muted});
      SetMediaItemInfo_Value(item, "B_MUTE", 1.0);
    }

    g_session.scatters.push_back(preview);
  };

  for (const auto& layer : event.layers) visit(layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) visit(layer);
  }
}

double dbToLinear(double db) {
  return db <= -96 ? 0.0 : std::pow(10.0, db / 20.0);
}

void clearScatterItems() {
  for (auto& layer : g_session.scatters) {
    for (MediaItem* item : layer.realized) {
      if (item != nullptr && layer.track != nullptr && DeleteTrackMediaItem != nullptr) {
        DeleteTrackMediaItem(layer.track, item);
      }
    }
    layer.realized.clear();
  }
}

void realiseScatter(int pass) {
  if (g_session.scatters.empty() || !g_session.hasSegment) return;
  if (AddMediaItemToTrack == nullptr || AddTakeToMediaItem == nullptr ||
      SetMediaItemTake_Source == nullptr || PCM_Source_CreateFromFile == nullptr) {
    return;
  }

  clearScatterItems();

  const std::string eventKey =
      g_session.eventId.empty() ? "event" : g_session.eventId;

  for (auto& layer : g_session.scatters) {
    model::ScatterConfig config;
    config.scatter = &layer.scatter;
    config.eventId = eventKey;
    config.layerId = layer.layerId;
    config.pass = pass;
    config.baseSeed = g_session.scatterSeed;
    config.layerStart = g_session.segmentStart;
    config.layerEnd = g_session.segmentEnd;
    config.entryTime = g_session.segmentStart;
    config.spawnRate = g_session.scatterRateOverride >= 0
                           ? g_session.scatterRateOverride
                           : layer.scatter.spawnRate;

    const model::ScatterPlan plan = model::planScatter(config, layer.state);
    layer.state = plan.state;

    constexpr std::size_t kMaxRealisedSpawns = 5000;
    if (plan.spawns.size() > kMaxRealisedSpawns) {
      if (ShowConsoleMsg != nullptr) {
        const std::string message =
            "Sprout: scatter \"" + layer.layerName + "\" would realise " +
            std::to_string(plan.spawns.size()) + " spawns; capped at " +
            std::to_string(kMaxRealisedSpawns) + ". Lower the rate or shorten the span.\n";
        ShowConsoleMsg(message.c_str());
      }
      continue;
    }

    for (const auto& spawn : plan.spawns) {
      if (spawn.audio.empty()) continue;
      PCM_source* source = PCM_Source_CreateFromFile(spawn.audio.c_str());
      if (source == nullptr || !source->IsAvailable()) {
        if (source != nullptr) delete source;
        continue;
      }

      const double sourceLength = source->GetLength();
      const double available = g_session.segmentEnd - spawn.at;
      if (sourceLength <= 0 || available <= 0) {
        delete source;
        continue;
      }

      MediaItem* item = AddMediaItemToTrack(layer.track);
      if (item == nullptr) {
        delete source;
        continue;
      }
      MediaItem_Take* take = AddTakeToMediaItem(item);
      if (take == nullptr) {
        delete source;
        if (DeleteTrackMediaItem != nullptr) DeleteTrackMediaItem(layer.track, item);
        continue;
      }

      SetMediaItemTake_Source(take, source);
      SetMediaItemInfo_Value(item, "D_POSITION", spawn.at);
      SetMediaItemInfo_Value(item, "D_LENGTH",
                             std::max(0.01, std::min(sourceLength, available)));
      SetMediaItemInfo_Value(item, "B_LOOPSRC", 0.0);
      if (SetMediaItemTakeInfo_Value != nullptr) {
        SetMediaItemTakeInfo_Value(take, "D_STARTOFFS", 0.0);
        SetMediaItemTakeInfo_Value(take, "D_PLAYRATE", 1.0);
        SetMediaItemTakeInfo_Value(take, "D_PITCH", spawn.pitchSemitones);
        SetMediaItemTakeInfo_Value(take, "D_VOL", dbToLinear(spawn.gainDb));
        SetMediaItemTakeInfo_Value(take, "D_PAN", spawn.pan);
      }
      layer.realized.push_back(item);
    }

    if (ShowConsoleMsg != nullptr) {
      std::string message = "Sprout: scatter \"" + layer.layerName + "\" pass " +
                            std::to_string(pass + 1) + ": " +
                            std::to_string(layer.realized.size()) + " spawn(s)";
      if (config.spawnRate <= 0) message += " (rate 0: silent)";
      ShowConsoleMsg((message + "\n").c_str());
      for (const auto& spawn : plan.spawns) {
        std::string detail =
            "Sprout: scatter spawn " + formatSeconds(spawn.at) + "s \"" +
            spawn.itemId + "\" pan=" + std::to_string(spawn.pan) +
            " gain=" + std::to_string(spawn.gainDb) +
            " pitch=" + std::to_string(spawn.pitchSemitones) + "\n";
        ShowConsoleMsg(detail.c_str());
      }
    }
  }

  if (UpdateTimeline != nullptr) UpdateTimeline();
  if (UpdateArrange != nullptr) UpdateArrange();
}

void restoreScatterPool() {
  for (const auto& layer : g_session.scatters) {
    for (const auto& pool : layer.pool) {
      if (pool.first != nullptr) {
        SetMediaItemInfo_Value(pool.first, "B_MUTE", pool.second ? 1.0 : 0.0);
      }
    }
  }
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
  if (event != nullptr) {
    buildPlaylists(*event);
    buildScatters(*event);
  }
  g_session.hasLoop = GetSet_LoopTimeRange != nullptr;
  if (GetSet_LoopTimeRange != nullptr) {
    GetSet_LoopTimeRange(false, true, &g_session.loopStart, &g_session.loopEnd, false);
  }
  g_session.repeat = GetSetRepeat(-1);
  g_session.cursor = GetCursorPosition();
  g_session.playState = GetPlayState != nullptr ? GetPlayState() : 0;
  g_session.transportSeenPlaying = (g_session.playState & 1) != 0;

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
  g_session.pass = 0;
  applyPlaylistPass(0);
  realiseScatter(0);
  if (g_session.hasSegment) g_session.lastPlayPosition = g_session.segmentStart;
  if (g_session.playState == 0 && Main_OnCommand != nullptr) {
    Main_OnCommand(1007, 0);  // Transport: Play
    g_session.startedPlayback = true;
  }
  if (UpdateArrange != nullptr) UpdateArrange();

  g_session.active = true;

  PreviewFxReport fxReport;
  if (event != nullptr) fxReport = eventFxReport(*event);

  std::string message =
      "Sprout: previewing \"" +
      (event != nullptr ? event->name : trackName(eventTrack)) + "\"; isolated " +
      std::to_string(plan.mute.size()) + " track(s) from other events";
  if (g_session.hasSegment) {
    message += "; looping " + formatSeconds(g_session.segmentStart) + "-" +
               formatSeconds(g_session.segmentEnd) + " s";
  }
  if (!g_session.playlists.empty()) {
    message += "; switching " + std::to_string(g_session.playlists.size()) +
               " playlist layer(s) per pass";
  }
  if (!g_session.scatters.empty()) {
    message += "; realising " + std::to_string(g_session.scatters.size()) +
               " scatter layer(s)";
  }
  if (fxReport.total() > 0 || fxReport.unregistered > 0) {
    message += "; FX " + std::to_string(fxReport.total()) + " (" +
               std::to_string(fxReport.present) + " present, " +
               std::to_string(fxReport.missing) + " missing, " +
               std::to_string(fxReport.unsupported) + " unsupported";
    if (fxReport.unregistered > 0) {
      message += ", " + std::to_string(fxReport.unregistered) + " unregistered";
    }
    message += ")";
    if (!fxReport.text.empty() && ShowConsoleMsg != nullptr) {
      ShowConsoleMsg(("Sprout: preview FX providers:\n" + fxReport.text).c_str());
    }
  }
  const std::vector<std::string> approximations = residualApproximations();
  if (!approximations.empty() && ShowConsoleMsg != nullptr) {
    std::string text = "Sprout: preview approximations:\n";
    for (const std::string& item : approximations) text += "  - " + item + "\n";
    ShowConsoleMsg(text.c_str());
  }
  if (g_session.startedPlayback) message += "; playing";
  message += ".";
  return {true, message};
}

namespace {
PreviewResult endSession(bool stopTransport) {
  if (!g_session.active) {
    return {true, "Sprout: no preview is active."};
  }

  const std::size_t restored = g_session.mutes.size();
  const bool stoppedPlayback = g_session.startedPlayback && stopTransport;
  if (stoppedPlayback && Main_OnCommand != nullptr) {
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
}  // namespace

PreviewResult stop() { return endSession(true); }

bool isActive() { return g_session.active; }

PreviewResult restart() {
  if (!g_session.active) {
    return {true, "Sprout: no preview is active."};
  }
  stop();
  return start();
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
      g_session.pass += 1;
      applyPlaylistPass(g_session.pass);
      realiseScatter(g_session.pass);
      g_session.lastPlayPosition = target->start;
      if (UpdateArrange != nullptr) UpdateArrange();
      return {true, "Sprout: preview jumped to \"" + target->name + "\"."};
    }
  }

  if (g_session.hasSegment) {
    setLoop(g_session.segmentStart, g_session.segmentEnd);
    g_session.pass += 1;
    applyPlaylistPass(g_session.pass);
    realiseScatter(g_session.pass);
    g_session.lastPlayPosition = g_session.segmentStart;
    if (UpdateArrange != nullptr) UpdateArrange();
    return {true, "Sprout: preview jumped to the start segment."};
  }

  return {false, "Sprout: select a region or place the cursor inside one."};
}

PreviewResult scatterSettings() {
  if (!g_session.active) {
    return {false, "Sprout: start preview first."};
  }
  if (g_session.scatters.empty()) {
    return {false, "Sprout: the previewed event has no scatter layers."};
  }
  if (!g_session.hasSegment) {
    return {false,
            "Sprout: scatter preview needs a timeline segment or event span."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build is missing the settings dialog."};
  }

  const double currentRate =
      g_session.scatterRateOverride >= 0 ? g_session.scatterRateOverride
                                         : g_session.scatters.front().scatter.spawnRate;
  char values[256] = {};
  std::snprintf(values, sizeof(values), "%u,%.6g",
                static_cast<unsigned>(g_session.scatterSeed), currentRate);
  if (!GetUserInputs("Sprout: Preview scatter", 2,
                     "Seed,Spawn rate (0 = silent)", values,
                     static_cast<int>(sizeof(values)))) {
    return {true, "Sprout: scatter preview settings unchanged."};
  }

  const std::string input(values);
  const std::size_t comma = input.find(',');
  if (comma == std::string::npos) {
    return {false, "Sprout: the scatter dialog returned an unexpected value."};
  }
  const std::string seedText = input.substr(0, comma);
  const std::string rateText = input.substr(comma + 1);
  g_session.scatterSeed =
      static_cast<std::uint32_t>(std::strtoul(seedText.c_str(), nullptr, 10));
  g_session.scatterRateOverride = std::strtod(rateText.c_str(), nullptr);
  realiseScatter(g_session.pass);

  return {true, "Sprout: scatter preview re-realised with seed " +
                    std::to_string(g_session.scatterSeed) + " and rate " +
                    formatSeconds(g_session.scatterRateOverride) + " per second."};
}

bool timerTick() {
  if (!g_session.active || GetPlayState == nullptr) return false;

  const int playState = GetPlayState();
  if ((playState & 1) != 0) {
    g_session.transportSeenPlaying = true;
  } else if (transportLeftPlayback(g_session.transportSeenPlaying, playState)) {
    const PreviewResult result = endSession(false);
    if (ShowConsoleMsg != nullptr) ShowConsoleMsg((result.message + "\n").c_str());
    return true;
  }

  if (g_session.playlists.empty() || !g_session.hasSegment) return false;
  if (GetPlayPosition == nullptr || (playState & 1) == 0) return false;

  const double position = GetPlayPosition();
  if (position + 0.05 < g_session.lastPlayPosition) {
    g_session.pass += 1;
    applyPlaylistPass(g_session.pass);
    realiseScatter(g_session.pass);
  }
  g_session.lastPlayPosition = position;
  return false;
}

}  // namespace sprout::preview

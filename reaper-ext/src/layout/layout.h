#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "metadata/metadata.h"

namespace sprout::layout {

/** One REAPER region as the adapter sees it (EXP-4). */
struct RegionSnapshot {
  /** Stable REAPER region GUID, used as the metadata key. */
  std::string guid;
  std::string name;
  double start = 0;
  double end = 0;
};

/** Segment metadata stored on the event track for one region. */
struct TrackSegment {
  std::string id;
  /** Raw `SPROUT_SEGMENT_LOOP` value; empty means the default (false). */
  std::string loop;
};

/** One audio item as the adapter sees it: a playlist variation or scatter pool item. */
struct LayoutVariation {
  std::string id;
  std::string slug;
  std::string name;
  std::string audio;
  int lane = 0;
  double position = 0;
  double length = 0;
  double startOffset = 0;
  double playrate = 1;
  bool loop = false;
  /** Source length in seconds, before any item trimming. */
  double sourceLength = 0;
  int takeFxCount = 0;
  /** Item/take gain and take pan. Gain is baked at export, preview-only in the player. */
  double gainDb = 0;
  double pan = 0;
  /** Item fade-in/out lengths and REAPER curve shapes, baked at export. */
  double fadeInSec = 0;
  double fadeOutSec = 0;
  int fadeInShape = 1;
  int fadeOutShape = 1;
  /** Playlist selection weight. */
  double weight = 1;
  /** Item is muted in REAPER; keep it in the pool but render it silently. */
  bool muted = false;
  /** Opaque MediaItem* for the extension; null in portable tests. */
  void* item = nullptr;
  /** Optional named variation group (PLA-8). */
  std::string group;
};

/** One track as the REAPER adapter sees it; the parser itself has no REAPER types. */
struct TrackSnapshot {
  std::string name;
  int folderDelta = 0;
  std::string bankId;
  std::string bankName;
  std::string eventId;
  std::string eventType;
  int itemCount = 0;
  /** Distinct fixed lanes that contain items (0 for ordinary tracks). */
  int laneCount = 0;
  int fixedLanes = 0;
  /** Stable group id, or empty when this track is not a group folder. */
  std::string groupId;
  /** Canonical bank FX chain (`SPROUT_FX`) authored on an event/group folder. */
  std::string fxSpec;
  /** Custom extension FX chain (`SPROUT_EXT_FX`) authored on an event/group folder. */
  std::string extFxSpec;
  /** Typed runtime parameters (`SPROUT_PARAMS`) on a bank/event/group folder. */
  std::string paramsSpec;
  /** Stable event slug, or empty when the project has not been prepared yet. */
  std::string eventSlug;
  /** Stable layer id/slug, or empty when the project has not been prepared yet. */
  std::string layerId;
  std::string layerSlug;
  /** Event-level start segment (SPROUT_START_SEGMENT). */
  std::string startSegmentId;
  /** Segment metadata keyed by region GUID. */
  std::map<std::string, TrackSegment> segments;
  /** Audio items in project order. */
  std::vector<LayoutVariation> variations;
  int trackFxCount = 0;
  /** FX on any folder ancestor (group or event folder). */
  int parentFxCount = 0;
  /** Track fader/pan, carried into the bank as layer gain/pan. */
  double gainDb = 0;
  double pan = 0;
  /** Playlist settings, defaulted when the track has no metadata. */
  std::string playlistMode = "random";
  bool avoidImmediateRepeat = true;
  /** True when the track carries any SPROUT_SCATTER_* metadata. */
  bool scatter = false;
  double scatterRate = 4;
  double scatterRateRandom = 0.25;
  int scatterMaxCount = 0;
  int scatterMaxConcurrent = 8;
  double scatterPanSpread = 0.5;
  double scatterGainRandomDb = 0;
  double scatterPitchRandomSemitones = 0;
  double scatterCooldownSec = 0;
  bool scatterAvoidRepeat = true;
  /** Raw `SPROUT_PARAM_reverbSend` value from P_EXT. */
  std::string bankReverbSend;
  /** Event jump timing in seconds (EVT-11, EVT-12). */
  double defaultCrossfadeSec = 0.05;
  double edgeFadeSec = 0.005;
  /** Event retrigger cooldown in seconds (EVT-13). */
  double eventCooldownSec = 0;
  /** Project track index; -1 when unavailable. */
  int trackIndex = -1;
  /** Named variation-group selector and fallback on a playlist layer (PLA-8, PLA-9). */
  std::string playlistSelector;
  std::string playlistDefaultGroup;
  /** Lane-to-group fallback map for item replacement (EXP-40). */
  std::map<int, std::string> playlistGroups;
};

struct LayoutLayer {
  std::string id;
  std::string slug;
  std::string name;
  /** `audio`, `playlist`, `scatter` or `empty`. */
  std::string mode;
  int itemCount = 0;
  int laneCount = 0;
  int fixedLanes = 0;
  int trackFxCount = 0;
  int parentFxCount = 0;
  double gainDb = 0;
  double pan = 0;
  std::string playlistMode = "random";
  bool avoidImmediateRepeat = true;
  double scatterRate = 4;
  double scatterRateRandom = 0.25;
  int scatterMaxCount = 0;
  int scatterMaxConcurrent = 8;
  double scatterPanSpread = 0.5;
  double scatterGainRandomDb = 0;
  double scatterPitchRandomSemitones = 0;
  double scatterCooldownSec = 0;
  bool scatterAvoidRepeat = true;
  std::vector<LayoutVariation> variations;
  /** Project track index; -1 when unavailable. */
  int trackIndex = -1;
  /** Named variation-group selector and fallback on a playlist layer (PLA-8, PLA-9). */
  std::string playlistSelector;
  std::string playlistDefaultGroup;
};

/** One canonical core processor in an event or group bank FX chain (FX-1…FX-3). */
using LayoutFx = metadata::FxSpec;

/** One custom extension FX on an event or group (EXP-33). */
using LayoutExtFx = metadata::ExtFxSpec;

/** One typed runtime parameter from SPROUT_PARAMS (PAR-1…PAR-11). */
using LayoutParameter = metadata::ParameterSpec;

struct LayoutGroup {
  std::string id;
  std::string name;
  double gainDb = 0;
  double pan = 0;
  std::vector<LayoutFx> fx;
  std::vector<LayoutExtFx> extFx;
  std::vector<LayoutParameter> parameters;
  std::vector<LayoutLayer> layers;
  /** Project track index of the group folder; -1 when unavailable. */
  int trackIndex = -1;
};

struct LayoutSegment {
  std::string id;
  std::string name;
  std::string regionGuid;
  double start = 0;
  double end = 0;
  bool loop = false;
};

struct LayoutEvent {
  std::string id;
  std::string slug;
  std::string name;
  std::string type;
  std::string startSegmentId;
  /** Jump crossfade and click-safe edge fade in seconds (EVT-11, EVT-12). */
  double defaultCrossfadeSec = 0.05;
  double edgeFadeSec = 0.005;
  /** Retrigger cooldown in seconds (EVT-13). */
  double cooldownSec = 0;
  std::vector<LayoutSegment> segments;
  std::vector<LayoutLayer> layers;
  std::vector<LayoutGroup> groups;
  std::vector<LayoutFx> fx;
  std::vector<LayoutExtFx> extFx;
  std::vector<LayoutParameter> parameters;
  /** Project track index of the event folder; -1 when unavailable. */
  int trackIndex = -1;
};

struct LayoutBank {
  std::string id;
  std::string slug;
  std::string name;
  /** Bank-scoped parameters that have a v1 property target. */
  std::map<std::string, double> parameters;
  /** Typed bank parameters from SPROUT_PARAMS. */
  std::vector<LayoutParameter> parameterSpecs;
  std::vector<LayoutEvent> events;
  /** Project track index of the bank folder; -1 when unavailable. */
  int trackIndex = -1;
};

struct ProjectLayout {
  std::vector<LayoutBank> banks;
  /** Every region in the project, so the inspector can show unassigned ones. */
  std::vector<RegionSnapshot> regions;
  /** Problems that must block export (EXP-25, EXP-26). */
  std::vector<std::string> errors;
  /** Authoring smells that do not block export. */
  std::vector<std::string> warnings;
};

/** Build the tree without project regions (used by layout-only callers/tests). */
ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks);

/** Build the bank/event/group/layer tree and map regions to timeline segments. */
ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks,
                           const std::vector<RegionSnapshot>& regions);

bool hasBlockingErrors(const ProjectLayout& layout);

/** Human-readable dump for the REAPER console. */
std::string describeLayout(const ProjectLayout& layout);

// ---------------------------------------------------------------------------
// Authoring helpers (pure, no REAPER types)
// ---------------------------------------------------------------------------

/** Sum of folder deltas, clamped at zero. */
int finalFolderDepth(const std::vector<int>& deltas);

/**
 * Delta adjustment for the last track so the project ends at `targetDepth`.
 * Positive opens folders, negative closes them.
 */
int folderDepthAdjustment(const std::vector<int>& deltas, int targetDepth);

/** Lowercase ASCII slug: runs of non-alphanumerics become one hyphen. */
std::string slugify(const std::string& text);

/** `base`, or `base-2`, `base-3`, … until it is not in `existing`. */
std::string uniqueSlug(const std::string& base, const std::vector<std::string>& existing);

/** Deterministic UUIDv7 for tests. */
std::string makeUuidV7(std::uint64_t unixMilliseconds, std::uint64_t randomA,
                       std::uint64_t randomB);

/** Time-based UUIDv7 for new banks/events. */
std::string newUuidV7();

}  // namespace sprout::layout

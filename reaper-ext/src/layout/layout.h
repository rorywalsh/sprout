#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sprout::layout {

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
};

struct LayoutLayer {
  std::string name;
  int itemCount = 0;
  int laneCount = 0;
  int fixedLanes = 0;
};

struct LayoutGroup {
  std::string name;
  std::vector<LayoutLayer> layers;
};

struct LayoutEvent {
  std::string id;
  std::string name;
  std::string type;
  std::vector<LayoutLayer> layers;
  std::vector<LayoutGroup> groups;
};

struct LayoutBank {
  std::string id;
  std::string name;
  std::vector<LayoutEvent> events;
};

struct ProjectLayout {
  std::vector<LayoutBank> banks;
  /** Problems that must block export (EXP-25, EXP-26). */
  std::vector<std::string> errors;
  /** Authoring smells that do not block export. */
  std::vector<std::string> warnings;
};

/** Build the bank/event/group/layer tree from flat tracks (EXP-20, EXP-25). */
ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks);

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

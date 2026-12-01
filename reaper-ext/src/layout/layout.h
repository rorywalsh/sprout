#pragma once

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
  std::vector<std::string> warnings;
};

/** Build the bank/event/group/layer tree from flat tracks (EXP-20, EXP-25). */
ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks);

/** Human-readable dump for the REAPER console. */
std::string describeLayout(const ProjectLayout& layout);

}  // namespace sprout::layout

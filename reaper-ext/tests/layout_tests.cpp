#include <cstdio>
#include <string>
#include <vector>

#include "layout/layout.h"

namespace {

using sprout::layout::ProjectLayout;
using sprout::layout::TrackSnapshot;

int g_failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
      g_failures += 1;                                                          \
    }                                                                           \
  } while (0)

bool contains(const std::vector<std::string>& values, const std::string& needle) {
  for (const auto& value : values) {
    if (value.find(needle) != std::string::npos) return true;
  }
  return false;
}

std::vector<TrackSnapshot> twoBankProject() {
  return {
      {"Core", 1, "bank_core", "Core Sound", "", "", 0, 0, 0},
      {"Footstep", 1, "", "", "evt_step", "action", 0, 0, 0},
      {"lyr_gravel", 0, "", "", "", "", 3, 3, 3},
      {"Distance", 1, "", "", "", "", 0, 0, 0},
      // The last child closes the group, event and bank in one delta.
      {"lyr_soft", -3, "", "", "", "", 2, 0, 0},
      {"Music", 1, "bank_music", "Music", "", "", 0, 0, 0},
      {"Ambience", 1, "", "", "evt_ambience", "timeline", 0, 0, 0},
      {"lyr_bed", -3, "", "", "", "", 1, 0, 0},
  };
}

void testTwoBankLayout() {
  const ProjectLayout layout = sprout::layout::detectLayout(twoBankProject());

  CHECK(layout.banks.size() == 2);
  CHECK(layout.warnings.empty());

  const auto& core = layout.banks[0];
  CHECK(core.id == "bank_core");
  CHECK(core.name == "Core Sound");
  CHECK(core.events.size() == 1);
  CHECK(core.events[0].id == "evt_step");
  CHECK(core.events[0].type == "action");
  CHECK(core.events[0].layers.size() == 1);
  CHECK(core.events[0].layers[0].laneCount == 3);
  CHECK(core.events[0].groups.size() == 1);
  CHECK(core.events[0].groups[0].name == "Distance");
  CHECK(core.events[0].groups[0].layers.size() == 1);
  CHECK(core.events[0].groups[0].layers[0].itemCount == 2);

  const auto& music = layout.banks[1];
  CHECK(music.id == "bank_music");
  CHECK(music.events.size() == 1);
  CHECK(music.events[0].type == "timeline");

  const std::string description = sprout::layout::describeLayout(layout);
  CHECK(description.find("bank \"Core Sound\" [bank_core]") != std::string::npos);
  CHECK(description.find("playlist, 3 lane(s)") != std::string::npos);
  CHECK(description.find("group \"Distance\"") != std::string::npos);
}

void testOrphanEvent() {
  const std::vector<TrackSnapshot> tracks = {
      {"Orphan", 1, "", "", "evt_orphan", "action", 0, 0, 0},
      {"lyr", -1, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.banks.empty());
  CHECK(contains(layout.warnings, "is not inside a bank folder"));
}

void testUnlabelledFolders() {
  const std::vector<TrackSnapshot> tracks = {
      {"NotABank", 1, "", "", "", "", 0, 0, 0},
      {"Child", -1, "", "", "", "", 0, 0, 0},
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"UnlabelledEvent", 1, "", "", "", "", 0, 0, 0},
      {"lyr", -2, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.banks.size() == 2);
  CHECK(contains(layout.warnings, "has no bank id"));
  CHECK(contains(layout.warnings, "has no event id"));
}

void testTrackOutsideEvent() {
  const std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Stray", -1, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.banks.size() == 1);
  CHECK(contains(layout.warnings, "outside any event"));
}

}  // namespace

int main() {
  testTwoBankLayout();
  testOrphanEvent();
  testUnlabelledFolders();
  testTrackOutsideEvent();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d layout check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("layout tests passed\n");
  return 0;
}

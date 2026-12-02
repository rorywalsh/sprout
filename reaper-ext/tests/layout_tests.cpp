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
  CHECK(layout.errors.empty());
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
  CHECK(contains(layout.errors, "is not inside a bank folder"));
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
  CHECK(contains(layout.errors, "missing or empty SPROUT_BANK_ID"));
  CHECK(contains(layout.errors, "missing or empty SPROUT_EVENT_ID"));
  CHECK(contains(layout.warnings, "missing or empty SPROUT_EVENT_TYPE"));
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

void testAuthoringHelpers() {
  using namespace sprout::layout;

  CHECK(slugify("Core Sound") == "core-sound");
  CHECK(slugify("  Music!!  ") == "music");
  CHECK(slugify("") == "bank");
  CHECK(uniqueSlug("Core", {"core"}) == "core-2");
  CHECK(uniqueSlug("Core", {"core", "core-2"}) == "core-3");
  CHECK(uniqueSlug("Fresh", {"core"}) == "fresh");

  const std::string first = makeUuidV7(0x0123456789abULL, 0xabc, 0x123456789abcdefULL);
  const std::string second = makeUuidV7(0x0123456789abULL, 0xabc, 0x123456789abcdefULL);
  const std::string third = makeUuidV7(0x0123456789abULL, 0xabd, 0x123456789abcdefULL);

  CHECK(first == second);
  CHECK(first != third);
  CHECK(first.size() == 36);
  CHECK(first[14] == '7');
  CHECK(first[19] == '8' || first[19] == '9' || first[19] == 'a' || first[19] == 'b');

  CHECK(finalFolderDepth({1, 1, 0}) == 2);
  CHECK(finalFolderDepth({1, -1}) == 0);
  CHECK(folderDepthAdjustment({1, 1, 0}, 1) == -1);
  CHECK(folderDepthAdjustment({1, -1}, 1) == 1);
  CHECK(folderDepthAdjustment({}, 0) == 0);
}

void testDuplicateBankIds() {
  const std::vector<TrackSnapshot> tracks = {
      {"One", 1, "bank_same", "One", "", "", 0, 0, 0},
      {"A", 1, "", "", "evt_a", "action", 0, 0, 0},
      {"l", -2, "", "", "", "", 1, 0, 0},
      {"Two", 1, "bank_same", "Two", "", "", 0, 0, 0},
      {"B", 1, "", "", "evt_b", "action", 0, 0, 0},
      {"l", -2, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(contains(layout.errors, "used by more than one bank"));
  CHECK(sprout::layout::hasBlockingErrors(layout));
}

void testDuplicateEventIds() {
  const std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"One", 1, "", "", "evt_same", "action", 0, 0, 0},
      {"l1", -1, "", "", "", "", 1, 0, 0},
      {"Two", 1, "", "", "evt_same", "action", 0, 0, 0},
      {"l2", -2, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(contains(layout.errors, "used by more than one event"));
}

void testNestedEvent() {
  const std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Outer", 1, "", "", "evt_outer", "action", 0, 0, 0},
      {"Inner", 1, "", "", "evt_inner", "action", 0, 0, 0},
      {"l", -3, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(contains(layout.errors, "is nested inside another event"));
}

void testEmptyBankAndEvent() {
  const std::vector<TrackSnapshot> emptyBank = {
      {"Empty", 0, "bank_empty", "Empty", "", "", 0, 0, 0},
  };
  const ProjectLayout bankLayout = sprout::layout::detectLayout(emptyBank);
  CHECK(bankLayout.banks.size() == 1);
  CHECK(bankLayout.banks[0].events.empty());
  CHECK(contains(bankLayout.warnings, "contains no event folders"));
  CHECK(!sprout::layout::hasBlockingErrors(bankLayout));

  const std::vector<TrackSnapshot> emptyEvent = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"EmptyEvent", 0, "", "", "evt_empty", "action", 0, 0, 0},
  };
  const ProjectLayout eventLayout = sprout::layout::detectLayout(emptyEvent);
  CHECK(eventLayout.banks.size() == 1);
  CHECK(eventLayout.banks[0].events.size() == 1);
  CHECK(!sprout::layout::hasBlockingErrors(eventLayout));
}

void testTimelineLayerTracks() {
  // sprout-timeline.rpp: a four-stem bed, one layer track per stem, no lanes.
  const std::vector<TrackSnapshot> tracks = {
      {"Bank 1", 1, "bank_music", "Bank 1", "", "", 0, 0, 0},
      {"Timeline 1", 1, "", "", "evt_timeline", "timeline", 0, 0, 0},
      {"Stem 1", 0, "", "", "", "", 1, 0, 0},
      {"Stem 2", 0, "", "", "", "", 1, 0, 0},
      {"Stem 3", 0, "", "", "", "", 1, 0, 0},
      {"Stem 4", -2, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.errors.empty());
  CHECK(layout.warnings.empty());
  CHECK(layout.banks.size() == 1);
  CHECK(layout.banks[0].events.size() == 1);

  const auto& event = layout.banks[0].events[0];
  CHECK(event.type == "timeline");
  CHECK(event.layers.size() == 4);

  for (const auto& layer : event.layers) {
    CHECK(layer.itemCount == 1);
    CHECK(layer.laneCount == 0);
  }

  const std::string description = sprout::layout::describeLayout(layout);
  CHECK(description.find("event \"Timeline 1\" (timeline)") != std::string::npos);
  CHECK(description.find("items, 1 item(s)") != std::string::npos);
  CHECK(description.find("playlist") == std::string::npos);
}

void testInvalidMetadata() {
  const std::vector<TrackSnapshot> tracks = {
      {"Bad Bank", 1, "bad id", "", "", "", 0, 0, 0},
      {"Bad Event", 1, "", "", "evt_bad", "music", 0, 0, 0},
      {"lyr", -2, "", "", "", "", 1, 0, 0},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(contains(layout.errors,
                 "bank folder \"Bad Bank\": SPROUT_BANK_ID \"bad id\" is not a valid id"));
  CHECK(contains(layout.errors,
                 "event \"Bad Event\": SPROUT_EVENT_TYPE \"music\" must be action or "
                 "timeline"));
  CHECK(contains(layout.warnings,
                 "bank folder \"Bad Bank\": missing or empty SPROUT_BANK_NAME"));
  CHECK(sprout::layout::hasBlockingErrors(layout));
}

}  // namespace

int main() {
  testTwoBankLayout();
  testOrphanEvent();
  testUnlabelledFolders();
  testTrackOutsideEvent();
  testAuthoringHelpers();
  testDuplicateBankIds();
  testDuplicateEventIds();
  testNestedEvent();
  testEmptyBankAndEvent();
  testInvalidMetadata();
  testTimelineLayerTracks();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d layout check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("layout tests passed\n");
  return 0;
}

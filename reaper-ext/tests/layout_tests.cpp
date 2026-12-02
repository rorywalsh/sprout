#include <cstdio>
#include <string>
#include <vector>

#include "layout/layout.h"

namespace {

using sprout::layout::ProjectLayout;
using sprout::layout::RegionSnapshot;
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
  CHECK(contains(layout.warnings, "timeline event \"Ambience\" has no segments"));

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
  // sprout-timeline.rpp: a four-stem bed, one layer track per stem, two regions.
  std::vector<TrackSnapshot> tracks = {
      {"Bank 1", 1, "bank_music", "Bank 1", "", "", 0, 0, 0},
      {"Timeline 1", 1, "", "", "evt_timeline", "timeline", 0, 0, 0},
      {"Stem 1", 0, "", "", "", "", 1, 0, 0},
      {"Stem 2", 0, "", "", "", "", 1, 0, 0},
      {"Stem 3", 0, "", "", "", "", 1, 0, 0},
      {"Stem 4", -2, "", "", "", "", 1, 0, 0},
  };
  tracks[1].startSegmentId = "seg_intro";
  tracks[1].segments["{R1}"] = {"seg_intro", "0"};
  tracks[1].segments["{R2}"] = {"seg_bed", "1"};

  const std::vector<RegionSnapshot> regions = {
      {"{R1}", "Intro", 0, 16},
      {"{R2}", "Bed", 16, 40},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
  CHECK(layout.errors.empty());
  CHECK(layout.warnings.empty());
  CHECK(layout.banks.size() == 1);
  CHECK(layout.banks[0].events.size() == 1);

  const auto& event = layout.banks[0].events[0];
  CHECK(event.type == "timeline");
  CHECK(event.layers.size() == 4);
  CHECK(event.startSegmentId == "seg_intro");
  CHECK(event.segments.size() == 2);
  CHECK(event.segments[0].id == "seg_intro");
  CHECK(event.segments[0].name == "Intro");
  CHECK(event.segments[0].start == 0);
  CHECK(event.segments[0].end == 16);
  CHECK(!event.segments[0].loop);
  CHECK(event.segments[1].id == "seg_bed");
  CHECK(event.segments[1].loop);

  for (const auto& layer : event.layers) {
    CHECK(layer.itemCount == 1);
    CHECK(layer.laneCount == 0);
  }

  const std::string description = sprout::layout::describeLayout(layout);
  CHECK(description.find("event \"Timeline 1\" (timeline)") != std::string::npos);
  CHECK(description.find("start segment: seg_intro") != std::string::npos);
  CHECK(description.find("segment \"Intro\" [seg_intro] 0.000-16.000") !=
        std::string::npos);
  CHECK(description.find("segment \"Bed\" [seg_bed] 16.000-40.000 loop") !=
        std::string::npos);
  CHECK(description.find("items, 1 item(s)") != std::string::npos);
  CHECK(description.find("playlist") == std::string::npos);
}

void testSegmentProject() {
  // sprout-segments.rpp: three regions, a legal gap, one looping segment.
  std::vector<TrackSnapshot> tracks = {
      {"Segments Bank", 1, "bank_segments", "Segments Bank", "", "", 0, 0, 0},
      {"Adaptive Music", 1, "", "", "evt_adaptive", "timeline", 0, 0, 0},
      {"Pad", 0, "", "", "", "", 1, 0, 0},
      {"Pulse", -2, "", "", "", "", 1, 0, 0},
  };
  tracks[1].startSegmentId = "seg_intro";
  tracks[1].segments["R1"] = {"seg_intro", "0"};
  tracks[1].segments["R2"] = {"seg_bed", "1"};
  tracks[1].segments["R3"] = {"seg_outro", "0"};

  const std::vector<RegionSnapshot> regions = {
      {"R1", "Intro", 0, 8},
      {"R2", "Bed", 10, 18},
      {"R3", "Outro", 18, 24},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
  CHECK(layout.errors.empty());
  CHECK(layout.warnings.empty());

  const auto& event = layout.banks[0].events[0];
  CHECK(event.startSegmentId == "seg_intro");
  CHECK(event.segments.size() == 3);
  CHECK(event.segments[0].id == "seg_intro");
  CHECK(event.segments[0].start == 0);
  CHECK(event.segments[0].end == 8);
  CHECK(!event.segments[0].loop);
  CHECK(event.segments[1].id == "seg_bed");
  CHECK(event.segments[1].start == 10);
  CHECK(event.segments[1].loop);
  CHECK(event.segments[2].id == "seg_outro");
  CHECK(event.segments[2].start == 18);

  const std::string description = sprout::layout::describeLayout(layout);
  CHECK(description.find("segment \"Intro\" [seg_intro] 0.000-8.000") !=
        std::string::npos);
  CHECK(description.find("segment \"Bed\" [seg_bed] 10.000-18.000 loop") !=
        std::string::npos);
  CHECK(description.find("segment \"Outro\" [seg_outro] 18.000-24.000") !=
        std::string::npos);
}

void testSegmentValidation() {
  const std::vector<TrackSnapshot> baseTracks = {
      {"Bank 1", 1, "bank_music", "Bank 1", "", "", 0, 0, 0},
      {"Timeline 1", 1, "", "", "evt_timeline", "timeline", 0, 0, 0},
      {"Stem 1", -2, "", "", "", "", 1, 0, 0},
  };

  const std::vector<RegionSnapshot> regions = {
      {"{R1}", "Intro", 0, 10},
      {"{R2}", "Bed", 5, 15},
      {"{R3}", "Outro", 20, 30},
  };

  {
    std::vector<TrackSnapshot> tracks = baseTracks;
    tracks[1].segments["{R1}"] = {"seg_intro", "0"};
    tracks[1].segments["{R2}"] = {"seg_bed", "1"};
    const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
    CHECK(contains(layout.errors, "overlap"));
    CHECK(contains(layout.errors, "has segments but no start segment"));
    CHECK(contains(layout.warnings, "region \"Outro\""));
  }

  {
    std::vector<TrackSnapshot> tracks = baseTracks;
    tracks[1].startSegmentId = "seg_missing";
    tracks[1].segments["{R1}"] = {"seg_intro", "0"};
    const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
    CHECK(contains(layout.errors, "start segment \"seg_missing\" is not one of"));
  }

  {
    std::vector<TrackSnapshot> tracks = baseTracks;
    tracks[1].startSegmentId = "seg_same";
    tracks[1].segments["{R1}"] = {"seg_same", "0"};
    tracks[1].segments["{R2}"] = {"seg_same", "0"};
    const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
    CHECK(contains(layout.errors, "is used by more than one region"));
  }

  {
    std::vector<TrackSnapshot> tracks = baseTracks;
    tracks[1].startSegmentId = "seg_intro";
    tracks[1].segments["{R1}"] = {"seg_intro", "maybe"};
    const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
    CHECK(contains(layout.errors, "must be 0 or 1"));
  }

  {
    std::vector<TrackSnapshot> tracks = baseTracks;
    tracks[1].startSegmentId = "seg_intro";
    tracks[1].segments["{R1}"] = {"seg_intro", "0"};
    tracks[1].segments["{MISSING}"] = {"seg_missing", "0"};
    const ProjectLayout layout = sprout::layout::detectLayout(tracks, regions);
    CHECK(contains(layout.warnings,
                   "segment metadata references region {MISSING}, which does not exist"));
  }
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
  testSegmentProject();
  testSegmentValidation();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d layout check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("layout tests passed\n");
  return 0;
}

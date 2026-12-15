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
  std::vector<TrackSnapshot> tracks = {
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

  tracks[1].eventSlug = "footstep";
  tracks[2].layerId = "lyr_gravel_id";
  tracks[2].layerSlug = "footsteps";
  tracks[2].variations = {
      {"var_18", "variation-18", "variation_18", "footsteps/18.ogg", 0, 0, 0.8},
      {"var_28", "variation-28", "variation_28", "footsteps/28.ogg", 1, 0, 0.8},
      {"var_38", "variation-38", "variation_38", "footsteps/38.ogg", 2, 0, 0.8},
  };

  tracks[4].layerId = "lyr_soft_id";
  tracks[4].layerSlug = "soft";
  tracks[4].variations = {
      {"var_soft_1", "soft-1", "soft_1", "soft/1.ogg", 0, 0, 1},
      {"var_soft_2", "soft-2", "soft_2", "soft/2.ogg", 0, 1, 1},
  };

  tracks[6].eventSlug = "ambience";
  tracks[7].layerId = "lyr_bed_id";
  tracks[7].layerSlug = "bed";
  tracks[7].variations = {
      {"var_bed", "bed", "bed", "bed.ogg", 0, 0, 10},
  };

  tracks[3].groupId = "grp_distance";

  tracks[0].bankReverbSend = "0.4";
  tracks[5].bankReverbSend = "0.2";
  return tracks;
}

void testTwoBankLayout() {
  const ProjectLayout layout = sprout::layout::detectLayout(twoBankProject());

  CHECK(layout.banks.size() == 2);
  CHECK(layout.errors.empty());
  CHECK(contains(layout.warnings, "timeline event \"Ambience\" has no segments"));

  const auto& core = layout.banks[0];
  CHECK(core.id == "bank_core");
  CHECK(core.slug == "core-sound");
  CHECK(core.name == "Core Sound");
  CHECK(core.parameters.at("reverbSend") == 0.4);
  CHECK(core.events.size() == 1);
  CHECK(core.events[0].id == "evt_step");
  CHECK(core.events[0].type == "action");
  CHECK(core.events[0].layers.size() == 1);
  CHECK(core.events[0].layers[0].laneCount == 3);
  CHECK(core.events[0].groups.size() == 1);
  CHECK(core.events[0].groups[0].id == "grp_distance");
  CHECK(core.events[0].groups[0].name == "Distance");
  CHECK(core.events[0].groups[0].layers.size() == 1);
  CHECK(core.events[0].groups[0].layers[0].itemCount == 2);

  const auto& music = layout.banks[1];
  CHECK(music.id == "bank_music");
  CHECK(music.parameters.at("reverbSend") == 0.2);
  CHECK(music.events.size() == 1);
  CHECK(music.events[0].type == "timeline");

  const std::string description = sprout::layout::describeLayout(layout);
  CHECK(description.find("bank \"Core Sound\" [bank_core]") != std::string::npos);
  CHECK(description.find("playlist, 3 variation(s)") != std::string::npos);
  CHECK(description.find("slug=footsteps") != std::string::npos);
  CHECK(description.find(
            "variation \"variation_18\" [var_18] slug=variation-18 lane=0") !=
        std::string::npos);
  CHECK(description.find("group \"Distance\"") != std::string::npos);
}

void testInvalidBankReverbSend() {
  std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Step", 1, "", "", "evt_step", "action", 0, 0, 0},
      {"lyr", -2, "", "", "", "", 1, 0, 0},
  };
  tracks[0].bankReverbSend = "1.5";

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(contains(layout.errors, "reverbSend must be a number between 0 and 1"));
  CHECK(sprout::layout::hasBlockingErrors(layout));
}

void testGroupIds() {
  // A group without a stable id warns but still parses with a placeholder id.
  const std::vector<TrackSnapshot> missing = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt", "action", 0, 0, 0},
      {"Group", 1, "", "", "", "", 0, 0, 0},
      {"lyr", -3, "", "", "", "", 1, 0, 0},
  };
  const ProjectLayout missingLayout = sprout::layout::detectLayout(missing);
  CHECK(missingLayout.banks[0].events[0].groups.size() == 1);
  CHECK(missingLayout.banks[0].events[0].groups[0].id == "(no id)");
  CHECK(contains(missingLayout.warnings, "group \"Group\" has no stable id"));

  // A malformed group id is an error.
  std::vector<TrackSnapshot> invalid = missing;
  invalid[2].groupId = "bad id";
  const ProjectLayout invalidLayout = sprout::layout::detectLayout(invalid);
  CHECK(contains(invalidLayout.errors,
                 "SPROUT_GROUP_ID \"bad id\" is not a valid id"));
  CHECK(sprout::layout::hasBlockingErrors(invalidLayout));

  // Two groups in one event sharing an id is an error.
  std::vector<TrackSnapshot> duplicate = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt", "action", 0, 0, 0},
      {"Group A", 1, "", "", "", "", 0, 0, 0},
      {"lyr_a", -1, "", "", "", "", 1, 0, 0},
      {"Group B", 1, "", "", "", "", 0, 0, 0},
      {"lyr_b", -3, "", "", "", "", 1, 0, 0},
  };
  duplicate[2].groupId = "grp_same";
  duplicate[4].groupId = "grp_same";
  const ProjectLayout duplicateLayout = sprout::layout::detectLayout(duplicate);
  CHECK(contains(duplicateLayout.errors,
                 "group id \"grp_same\" is used by more than one group"));
}

void testBankFx() {
  // Canonical event/group FX are decoded from `SPROUT_FX`.
  std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt", "action", 0, 0, 0},
      {"Group", 1, "", "", "", "", 0, 0, 0},
      {"lyr", -3, "", "", "", "", 1, 0, 0},
  };
  tracks[1].fxSpec = "fx_gain|gain|0|gainDb=-3";
  tracks[2].groupId = "grp_far";
  tracks[2].fxSpec =
      "fx_lp|lowpass|0|cutoffHz=800,q=0.707;fx_comp|compressor|1|thresholdDb=-20,ratio=4";

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.errors.empty());
  const auto& event = layout.banks[0].events[0];
  CHECK(event.fx.size() == 1);
  CHECK(event.fx[0].id == "fx_gain");
  CHECK(event.fx[0].type == "gain");
  CHECK(event.fx[0].params.at("gainDb") == -3);
  CHECK(event.groups.size() == 1);
  CHECK(event.groups[0].fx.size() == 2);
  CHECK(event.groups[0].fx[0].id == "fx_lp");
  CHECK(event.groups[0].fx[0].type == "lowpass");
  CHECK(event.groups[0].fx[0].params.at("cutoffHz") == 800);
  CHECK(event.groups[0].fx[1].bypass);

  // A bank folder carrying FX blocks export (EXP-31).
  std::vector<TrackSnapshot> bankFx = tracks;
  bankFx[0].trackFxCount = 1;
  const ProjectLayout blocked = sprout::layout::detectLayout(bankFx);
  CHECK(contains(blocked.errors, "bank FX have no v1 scope"));
  CHECK(sprout::layout::hasBlockingErrors(blocked));

  // Malformed and duplicate processors are reported.
  std::vector<TrackSnapshot> badType = tracks;
  badType[2].fxSpec = "fx_lp|notatype|0|cutoffHz=800";
  const ProjectLayout badTypeLayout = sprout::layout::detectLayout(badType);
  CHECK(contains(badTypeLayout.errors, "unknown type"));

  std::vector<TrackSnapshot> duplicate = tracks;
  duplicate[1].fxSpec = "fx_dup|gain|0|gainDb=0";
  duplicate[2].fxSpec = "fx_dup|gain|0|gainDb=0";
  const ProjectLayout duplicateLayout = sprout::layout::detectLayout(duplicate);
  CHECK(contains(duplicateLayout.errors, "is used by more than one processor"));
}

void testExtensionFx() {
  std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt", "action", 0, 0, 0},
      {"Group", 1, "", "", "", "", 0, 0, 0},
      {"lyr", -3, "", "", "", "", 1, 0, 0},
  };
  tracks[1].extFxSpec = "fx_evt|cabbage|cabbage.sprout-lowpass|0|cutoff=800";
  tracks[2].groupId = "grp_far";
  tracks[2].extFxSpec = "fx_grp|csound|csound.grain|0|density=12";

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.errors.empty());
  const auto& event = layout.banks[0].events[0];
  CHECK(event.extFx.size() == 1);
  CHECK(event.extFx[0].id == "fx_evt");
  CHECK(event.extFx[0].vendor == "cabbage");
  CHECK(event.extFx[0].provider == "cabbage.sprout-lowpass");
  CHECK(event.extFx[0].params.at("cutoff") == 800);
  CHECK(event.groups.size() == 1);
  CHECK(event.groups[0].extFx.size() == 1);
  CHECK(event.groups[0].extFx[0].vendor == "csound");

  std::vector<TrackSnapshot> bad = tracks;
  bad[2].extFxSpec = "fx|BadVendor|provider|0|x=1";
  const ProjectLayout badLayout = sprout::layout::detectLayout(bad);
  CHECK(contains(badLayout.errors, "invalid vendor"));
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
  tracks[1].eventSlug = "timeline-1";
  tracks[1].startSegmentId = "seg_intro";
  tracks[1].segments["{R1}"] = {"seg_intro", "0"};
  tracks[1].segments["{R2}"] = {"seg_bed", "1"};

  tracks[2].layerId = "lyr_stem_1";
  tracks[2].layerSlug = "stem-1";
  tracks[2].variations = {{"var_stem_1", "stem-1", "stem 1", "stem-1.ogg", 0, 0, 30}};
  tracks[3].layerId = "lyr_stem_2";
  tracks[3].layerSlug = "stem-2";
  tracks[3].variations = {{"var_stem_2", "stem-2", "stem 2", "stem-2.ogg", 0, 0, 30}};
  tracks[4].layerId = "lyr_stem_3";
  tracks[4].layerSlug = "stem-3";
  tracks[4].variations = {{"var_stem_3", "stem-3", "stem 3", "stem-3.ogg", 0, 0, 30}};
  tracks[5].layerId = "lyr_stem_4";
  tracks[5].layerSlug = "stem-4";
  tracks[5].variations = {{"var_stem_4", "stem-4", "stem 4", "stem-4.ogg", 0, 0, 30}};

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
  CHECK(description.find("audio, 1 item") != std::string::npos);
  CHECK(description.find("slug=stem-1") != std::string::npos);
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
  tracks[1].eventSlug = "adaptive-music";
  tracks[1].startSegmentId = "seg_intro";
  tracks[1].defaultCrossfadeSec = 0.2;
  tracks[1].edgeFadeSec = 0.015;
  tracks[1].segments["R1"] = {"seg_intro", "0"};
  tracks[1].segments["R2"] = {"seg_bed", "1"};
  tracks[1].segments["R3"] = {"seg_outro", "0"};

  tracks[2].layerId = "lyr_pad";
  tracks[2].layerSlug = "pad";
  tracks[2].variations = {{"var_pad", "pad", "pad", "stem-1.ogg", 0, 0, 30}};
  tracks[3].layerId = "lyr_pulse";
  tracks[3].layerSlug = "pulse";
  tracks[3].variations = {{"var_pulse", "pulse", "pulse", "stem-3.ogg", 0, 0, 34}};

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
  CHECK(event.slug == "adaptive-music");
  CHECK(event.defaultCrossfadeSec == 0.2);
  CHECK(event.edgeFadeSec == 0.015);
  CHECK(event.layers.size() == 2);
  CHECK(event.layers[0].mode == "audio");
  CHECK(event.layers[0].slug == "pad");
  CHECK(event.layers[1].mode == "audio");
  CHECK(event.layers[1].slug == "pulse");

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

void testLayerSources() {
  std::vector<TrackSnapshot> tracks = {
      {"Bank", 1, "bank_layers", "Bank", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt_layers", "action", 0, 0, 0},
      {"Audio Layer", 0, "", "", "", "", 1, 0, 0},
      {"Playlist Layer", 0, "", "", "", "", 3, 3, 3},
      {"Scatter Layer", -2, "", "", "", "", 3, 0, 0},
  };
  tracks[1].eventSlug = "event";
  tracks[1].eventCooldownSec = 1.5;

  tracks[2].layerId = "lyr_audio";
  tracks[2].layerSlug = "audio";
  tracks[2].variations = {{"var_a", "audio", "audio", "audio.ogg", 0, 0, 5}};

  tracks[3].layerId = "lyr_playlist";
  tracks[3].layerSlug = "playlist";
  tracks[3].playlistMode = "shuffle";
  tracks[3].avoidImmediateRepeat = false;
  tracks[3].variations = {
      {"var_p1", "one", "one", "one.ogg", 0, 0, 5},
      {"var_p2", "two", "two", "two.ogg", 1, 0, 5},
      {"var_p3", "three", "three", "three.ogg", 2, 0, 5},
  };
  tracks[3].variations[0].weight = 2;

  tracks[4].layerId = "lyr_scatter";
  tracks[4].layerSlug = "scatter";
  tracks[4].parentFxCount = 1;
  // Scatter pool items are stacked lanes; the scatter metadata wins over the
  // fixed-lane layout that would otherwise mean a playlist.
  tracks[4].scatter = true;
  tracks[4].fixedLanes = 3;
  tracks[4].laneCount = 3;
  tracks[4].variations = {
      {"var_s1", "s1", "s1", "s1.ogg", 0, 0, 1},
      {"var_s2", "s2", "s2", "s2.ogg", 1, 0, 1},
      {"var_s3", "s3", "s3", "s3.ogg", 2, 0, 1},
  };

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.errors.empty());
  CHECK(layout.warnings.empty());

  const auto& layers = layout.banks[0].events[0].layers;
  CHECK(layers.size() == 3);
  CHECK(layers[0].mode == "audio");
  CHECK(layers[0].variations.size() == 1);
  CHECK(layers[1].mode == "playlist");
  CHECK(layers[1].variations.size() == 3);
  CHECK(layers[1].playlistMode == "shuffle");
  CHECK(!layers[1].avoidImmediateRepeat);
  CHECK(layers[1].variations[0].weight == 2);
  CHECK(layout.banks[0].events[0].cooldownSec == 1.5);
  CHECK(layers[2].mode == "scatter");
  CHECK(layers[2].variations.size() == 3);
  CHECK(layers[2].parentFxCount == 1);

  CHECK(layout.banks[0].events[0].slug == "event");
  CHECK(layers[0].slug == "audio");
  CHECK(layers[1].id == "lyr_playlist");
}

void testStableIdsSurviveRename() {
  std::vector<TrackSnapshot> before = {
      {"Bank", 1, "bank_stable", "Bank", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt_stable", "action", 0, 0, 0},
      {"Original Layer Name", -2, "", "", "", "", 1, 0, 0},
  };
  before[1].eventSlug = "stable-event";
  before[2].layerId = "lyr_stable";
  before[2].layerSlug = "stable-layer";
  before[2].variations = {{"var_stable", "stable-variation", "original", "a.ogg", 0, 0, 1}};

  std::vector<TrackSnapshot> after = before;
  after[1].name = "Renamed Event";
  after[2].name = "Renamed Layer";
  after[2].variations[0].name = "Renamed Item";

  const ProjectLayout first = sprout::layout::detectLayout(before);
  const ProjectLayout second = sprout::layout::detectLayout(after);

  CHECK(first.errors.empty());
  CHECK(second.errors.empty());
  CHECK(first.banks[0].events[0].slug ==
        second.banks[0].events[0].slug);
  CHECK(first.banks[0].events[0].layers[0].slug ==
        second.banks[0].events[0].layers[0].slug);
  CHECK(first.banks[0].events[0].layers[0].variations[0].slug ==
        second.banks[0].events[0].layers[0].variations[0].slug);
  CHECK(first.banks[0].events[0].layers[0].id ==
        second.banks[0].events[0].layers[0].id);
}

void testLayerSourceValidation() {
  std::vector<TrackSnapshot> tracks = {
      {"Bank", 1, "bank_layers", "Bank", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt_layers", "action", 0, 0, 0},
      {"First", 0, "", "", "", "", 1, 0, 0},
      {"Second", -2, "", "", "", "", 1, 0, 0},
  };
  tracks[1].eventSlug = "event";
  tracks[2].layerId = "lyr_first";
  tracks[2].layerSlug = "same";
  tracks[2].variations = {{"var_1", "same", "one", "one.ogg", 0, 0, 1}};
  tracks[3].layerId = "lyr_second";
  tracks[3].layerSlug = "same";
  tracks[3].variations = {{"var_2", "same", "two", "two.ogg", 0, 0, 1}};

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(contains(layout.errors, "layer slug \"same\" is used by more than one layer"));

  std::vector<TrackSnapshot> missingSlug = {
      {"Bank", 1, "bank_layers", "Bank", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt_layers", "action", 0, 0, 0},
      {"Unprepared", -2, "", "", "", "", 1, 0, 0},
  };
  missingSlug[1].eventSlug = "event";
  missingSlug[2].layerId = "lyr_unprepared";
  missingSlug[2].variations = {{"var_u", "", "unprepared", "u.ogg", 0, 0, 1}};

  const ProjectLayout fallback = sprout::layout::detectLayout(missingSlug);
  CHECK(contains(fallback.warnings, "missing SPROUT_LAYER_SLUG"));
  CHECK(contains(fallback.warnings, "missing SPROUT_VARIATION_SLUG"));

  std::vector<TrackSnapshot> noAudio = missingSlug;
  noAudio[2].variations[0].audio.clear();
  const ProjectLayout broken = sprout::layout::detectLayout(noAudio);
  CHECK(contains(broken.errors, "has no audio source"));

  // The same layer slug in two events is fine; filenames are event-scoped.
  std::vector<TrackSnapshot> twoEvents = {
      {"Bank", 1, "bank_layers", "Bank", "", "", 0, 0, 0},
      {"One", 1, "", "", "evt_one", "action", 0, 0, 0},
      {"Pad", -1, "", "", "", "", 1, 0, 0},
      {"Two", 1, "", "", "evt_two", "action", 0, 0, 0},
      {"Pad", -2, "", "", "", "", 1, 0, 0},
  };
  twoEvents[1].eventSlug = "one";
  twoEvents[2].layerId = "lyr_one_pad";
  twoEvents[2].layerSlug = "pad";
  twoEvents[2].variations = {{"var_one", "one", "one", "one.ogg", 0, 0, 1}};
  twoEvents[3].eventSlug = "two";
  twoEvents[4].layerId = "lyr_two_pad";
  twoEvents[4].layerSlug = "pad";
  twoEvents[4].variations = {{"var_two", "two", "two", "two.ogg", 0, 0, 1}};

  const ProjectLayout shared = sprout::layout::detectLayout(twoEvents);
  CHECK(shared.errors.empty());
}

void testRuntimeParameters() {
  std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Event", 1, "", "", "evt_params", "action", 0, 0, 0},
      {"Group", 1, "", "", "", "", 0, 0, 0},
      {"lyr", -3, "", "", "", "", 1, 0, 0},
  };
  tracks[0].paramsSpec =
      "id=par_reverb,name=reverbSend,min=0,max=1,default=0.2,"
      "scope=bank,property=reverbSend";
  tracks[1].eventSlug = "params";
  tracks[1].paramsSpec =
      "id=par_gain,name=event_gain,min=-24,max=6,default=0,"
      "scope=event,property=gainDb;"
      "id=par_drive,name=tape_drive,min=0,max=1,default=0.4,"
      "scope=fx,groupId=master,fxId=fx_tape,providerParam=drive";
  tracks[1].extFxSpec = "fx_tape|cabbage|cabbage.sprout-tape|0|drive=0.4";
  tracks[2].groupId = "grp_far";
  tracks[2].paramsSpec =
      "id=par_layer,name=layer_gain,min=-12,max=3,default=0,"
      "scope=layer,layerId=lyr_layer,property=gainDb";
  tracks[3].layerId = "lyr_layer";

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.errors.empty());
  const auto& bank = layout.banks[0];
  CHECK(bank.parameterSpecs.size() == 1);
  CHECK(bank.parameterSpecs[0].name == "reverbSend");
  CHECK(bank.parameterSpecs[0].target.scope == "bank");

  const auto& event = bank.events[0];
  CHECK(event.parameters.size() == 2);
  CHECK(event.parameters[0].name == "event_gain");
  CHECK(event.parameters[0].target.property == "gainDb");
  CHECK(event.parameters[1].name == "tape_drive");
  CHECK(event.parameters[1].target.providerParam == "drive");
  CHECK(event.parameters[1].target.fxId == "fx_tape");
  CHECK(event.groups.size() == 1);
  CHECK(event.groups[0].parameters.size() == 1);
  CHECK(event.groups[0].parameters[0].target.layerId == "lyr_layer");

  // Duplicate names and bindings are event-scoped even when split across the
  // event folder and a group folder (PAR-3, PAR-7).
  std::vector<TrackSnapshot> duplicate = tracks;
  duplicate[1].paramsSpec +=
      ";id=par_shared,name=shared_target,min=0,max=1,default=0.5,"
      "scope=group,groupId=grp_far,property=gainDb";
  duplicate[2].paramsSpec +=
      ";id=par_other,name=event_gain,min=0,max=1,default=0.5,"
      "scope=group,groupId=grp_far,property=gainDb";
  const ProjectLayout duplicateLayout = sprout::layout::detectLayout(duplicate);
  CHECK(contains(duplicateLayout.errors,
                 "name is used more than once in event \"Event\""));
  CHECK(contains(duplicateLayout.errors,
                 "target is driven by more than one parameter in event \"Event\""));

  // A target that names a missing owner blocks export.
  std::vector<TrackSnapshot> missing = tracks;
  missing[1].paramsSpec +=
      ";id=par_missing,name=missing_fx,min=0,max=1,default=0.5,"
      "scope=fx,groupId=master,fxId=fx_missing,providerParam=amount";
  const ProjectLayout missingLayout = sprout::layout::detectLayout(missing);
  CHECK(contains(missingLayout.errors,
                 "target FX \"fx_missing\" does not exist in event \"Event\""));

  // Bad parameter records surface through the layout errors.
  std::vector<TrackSnapshot> bad = tracks;
  bad[1].paramsSpec =
      "id=par_bad,name=bad-name,min=2,max=1,default=0.5";
  const ProjectLayout badLayout = sprout::layout::detectLayout(bad);
  CHECK(contains(badLayout.errors, "must match [A-Za-z_]"));
  CHECK(contains(badLayout.errors, "is greater than max"));
}

void testVariationGroups() {
  std::vector<TrackSnapshot> tracks = {
      {"Core", 1, "bank_core", "Core", "", "", 0, 0, 0},
      {"Footsteps", 1, "", "", "evt_steps", "action", 0, 0, 0},
      {"lyr_steps", -2, "", "", "", "", 4, 4, 4},
  };
  tracks[1].eventSlug = "footsteps";
  tracks[2].layerId = "lyr_steps";
  tracks[2].layerSlug = "steps";
  tracks[2].playlistMode = "shuffle";
  tracks[2].playlistSelector = "surface";
  tracks[2].playlistDefaultGroup = "gravel";
  tracks[2].variations = {
      {"var_g1", "g1", "g1", "g1.ogg", 0, 0, 0.5},
      {"var_g2", "g2", "g2", "g2.ogg", 1, 0, 0.5},
      {"var_c1", "c1", "c1", "c1.ogg", 2, 0, 0.5},
      {"var_w1", "w1", "w1", "w1.ogg", 3, 0, 0.5},
  };
  tracks[2].variations[0].group = "gravel";
  tracks[2].variations[1].group = "gravel";
  tracks[2].variations[2].group = "concrete";
  tracks[2].variations[3].group = "wood";

  const ProjectLayout layout = sprout::layout::detectLayout(tracks);
  CHECK(layout.errors.empty());
  const auto& layer = layout.banks[0].events[0].layers[0];
  CHECK(layer.playlistSelector == "surface");
  CHECK(layer.playlistDefaultGroup == "gravel");
  CHECK(layer.variations[2].group == "concrete");

  // Replacing an item drops its item-level extension block; the track's
  // lane-group map restores the group for that lane (EXP-40).
  std::vector<TrackSnapshot> replaced = tracks;
  replaced[2].variations[2].group.clear();
  replaced[2].playlistGroups[2] = "concrete";
  const ProjectLayout replacedLayout = sprout::layout::detectLayout(replaced);
  CHECK(replacedLayout.errors.empty());
  CHECK(replacedLayout.banks[0].events[0].layers[0].variations[2].group == "concrete");

  std::vector<TrackSnapshot> noSelector = tracks;
  noSelector[2].playlistSelector.clear();
  const ProjectLayout noSelectorLayout = sprout::layout::detectLayout(noSelector);
  CHECK(contains(noSelectorLayout.errors,
                 "labels variations with groups but has no SPROUT_PLAYLIST_SELECTOR"));

  std::vector<TrackSnapshot> unknownDefault = tracks;
  unknownDefault[2].playlistDefaultGroup = "metal";
  const ProjectLayout unknownDefaultLayout =
      sprout::layout::detectLayout(unknownDefault);
  CHECK(contains(unknownDefaultLayout.errors,
                 "matches no variation group in the layer"));
}

}  // namespace

int main() {
  testTwoBankLayout();
  testInvalidBankReverbSend();
  testGroupIds();
  testBankFx();
  testExtensionFx();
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
  testLayerSources();
  testStableIdsSurviveRename();
  testLayerSourceValidation();
  testRuntimeParameters();
  testVariationGroups();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d layout check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("layout tests passed\n");
  return 0;
}

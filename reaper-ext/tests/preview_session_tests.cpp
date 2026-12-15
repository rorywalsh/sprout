#include <cstdio>
#include <string>

#include "preview_session_json.h"

namespace {

using sprout::layout::LayoutBank;
using sprout::layout::LayoutEvent;
using sprout::layout::LayoutGroup;
using sprout::layout::LayoutLayer;
using sprout::layout::LayoutSegment;
using sprout::layout::LayoutVariation;
using sprout::preview_session::buildBankJson;
using sprout::preview_session::buildSessionJson;

namespace metadata = sprout::metadata;

int g_failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
      g_failures += 1;                                                          \
    }                                                                           \
  } while (0)

bool contains(const std::string& text, const std::string& needle) {
  return text.find(needle) != std::string::npos;
}

LayoutVariation variation(const std::string& id, const std::string& audio,
                          double position, double startOffset, double length) {
  LayoutVariation result;
  result.id = id;
  result.audio = audio;
  result.position = position;
  result.startOffset = startOffset;
  result.length = length;
  result.weight = 1;
  return result;
}

void timelineBankNormalisesSegmentTimes() {
  LayoutBank bank;
  bank.id = "bank_test";
  bank.name = "Test Bank";

  LayoutEvent event;
  event.id = "evt_test";
  event.name = "Test Event";
  event.type = "timeline";
  event.startSegmentId = "seg_a";
  event.defaultCrossfadeSec = 0.25;
  event.edgeFadeSec = 0.01;
  event.segments.push_back({"seg_a", "A", "region-a", 10, 12, true});
  event.segments.push_back({"seg_b", "B", "region-b", 12, 15, true});

  LayoutLayer layer;
  layer.id = "lyr_test";
  layer.name = "Layer";
  layer.mode = "audio";
  layer.variations.push_back(
      variation("var_test", "audio/test.wav", 10, 1, 5));
  event.layers.push_back(layer);

  const std::string json = buildBankJson(
      bank, event,
      [](const std::string& path) { return "/abs/" + path; });

  CHECK(contains(json, "\"bankId\": \"bank_test\""));
  CHECK(contains(json, "\"startSegmentId\": \"seg_a\""));
  CHECK(contains(json, "\"duration\": 6"));
  CHECK(contains(json, "\"defaultCrossfadeSec\": 0.25"));
  // origin = item position (10) - source offset (1) = 9.
  CHECK(contains(json, "\"start\":1,\"end\":3"));
  CHECK(contains(json, "\"start\":3,\"end\":6"));
  CHECK(contains(json, "\"audio\":\"/abs/audio/test.wav\""));
  CHECK(contains(json, "\"loop\":true"));
}

void timelineBankAppliesPlayrate() {
  LayoutBank bank;
  bank.id = "bank_rate";

  LayoutEvent event;
  event.id = "evt_rate";
  event.type = "timeline";
  event.startSegmentId = "seg";
  event.segments.push_back({"seg", "Segment", "region", 10, 12, true});

  LayoutLayer layer;
  layer.id = "lyr_rate";
  layer.mode = "audio";
  LayoutVariation item = variation("var_rate", "rate.wav", 10, 1, 5);
  item.playrate = 2;
  layer.variations.push_back(item);
  event.layers.push_back(layer);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  // File time = startOffset + (project - position) * playrate.
  CHECK(contains(json, "\"start\":1,\"end\":5"));
  CHECK(contains(json, "\"duration\": 5"));
}

void actionBankKeepsPlaylistItems() {
  LayoutBank bank;
  bank.id = "bank_action";
  bank.name = "Action Bank";

  LayoutEvent event;
  event.id = "evt_action";
  event.name = "Action";
  event.type = "action";
  event.cooldownSec = 2.5;

  LayoutLayer layer;
  layer.id = "lyr_action";
  layer.name = "Variations";
  layer.mode = "playlist";
  layer.playlistMode = "shuffle";
  layer.avoidImmediateRepeat = false;
  LayoutVariation first = variation("var_a", "a.wav", 0, 0, 2.5);
  first.name = "Soft";
  first.weight = 3;
  LayoutVariation second = variation("var_b", "b.wav", 0, 0, 1);
  layer.variations = {first, second};
  event.layers.push_back(layer);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  CHECK(contains(json, "\"type\": \"action\""));
  CHECK(contains(json, "\"duration\": 2.5"));
  CHECK(contains(json, "\"mode\":\"shuffle\""));
  CHECK(contains(json, "\"avoidImmediateRepeat\":false"));
  CHECK(contains(json, "\"cooldownSec\": 2.5"));
  CHECK(contains(json, "\"items\":["));
  CHECK(contains(json, "\"id\":\"var_a\",\"name\":\"Soft\",\"audio\":\"a.wav\",\"weight\":3"));
  CHECK(contains(json, "\"id\":\"var_b\",\"audio\":\"b.wav\",\"weight\":1"));
}

void previewBankWritesScatterLayers() {
  LayoutBank bank;
  bank.id = "bank_scatter";
  bank.name = "Scatter Bank";

  LayoutEvent event;
  event.id = "evt_scatter";
  event.name = "Scatter";
  event.type = "timeline";
  event.startSegmentId = "seg_loop";
  event.segments.push_back({"seg_loop", "Loop", "region", 0, 8, true});

  LayoutLayer layer;
  layer.id = "lyr_traffic";
  layer.name = "Traffic";
  layer.mode = "scatter";
  layer.scatterRate = 4;
  layer.scatterRateRandom = 0.25;
  layer.scatterMaxConcurrent = 6;
  layer.scatterPanSpread = 0.5;
  layer.scatterGainRandomDb = 3;
  layer.scatterPitchRandomSemitones = 0.2;
  layer.scatterAvoidRepeat = true;
  layer.variations.push_back(variation("var_a", "a.wav", 0, 0, 0.8));
  layer.variations.push_back(variation("var_b", "b.wav", 1, 0, 0.8));
  layer.variations.push_back(variation("var_c", "c.wav", 2, 0, 0.8));
  event.layers.push_back(layer);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  // Timeline scatter spans the event length, not the item positions.
  CHECK(contains(json, "\"duration\":8"));
  CHECK(contains(json, "\"scatter\":{"));
  CHECK(contains(json, "\"spawnRate\":4"));
  CHECK(contains(json, "\"spawnRateRandom\":0.25"));
  CHECK(contains(json, "\"maxConcurrent\":6"));
  CHECK(contains(json, "\"panSpread\":0.5"));
  CHECK(contains(json, "\"gainRandomDb\":3"));
  CHECK(contains(json, "\"pitchRandomSemitones\":0.2"));
  CHECK(contains(json, "\"items\":["));
  CHECK(contains(json, "\"id\":\"var_b\",\"audio\":\"b.wav\",\"weight\":1"));
  CHECK(!contains(json, "\"playlist\""));
}

void actionScatterSpansPlacedItems() {
  LayoutBank bank;
  bank.id = "bank_scatter_action";

  LayoutEvent event;
  event.id = "evt_scatter_action";
  event.type = "action";

  LayoutLayer layer;
  layer.id = "lyr_scatter_action";
  layer.mode = "scatter";
  layer.scatterRate = 8;
  layer.variations.push_back(variation("var_a", "a.wav", 0, 0, 0.8));
  layer.variations.push_back(variation("var_b", "b.wav", 1, 0, 0.8));
  layer.variations.push_back(variation("var_c", "c.wav", 2, 0, 0.8));
  event.layers.push_back(layer);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  // Action scatter ends with the last placed item: 2 + 0.8.
  CHECK(contains(json, "\"duration\":2.8"));
  CHECK(contains(json, "\"scatter\":{"));
}

void previewBankPreservesGroupsFxAndParameters() {
  LayoutBank bank;
  bank.id = "bank_parity";
  bank.name = "Parity Bank";

  metadata::ParameterSpec bankParameter;
  bankParameter.id = "par_bank";
  bankParameter.name = "bankDrive";
  bankParameter.defaultValue = 0.5;
  bankParameter.min = 0;
  bankParameter.max = 1;
  bankParameter.hasTarget = true;
  bankParameter.target.scope = "bank";
  bankParameter.target.property = "reverbSend";
  bank.parameterSpecs.push_back(bankParameter);

  LayoutEvent event;
  event.id = "evt_parity";
  event.name = "Parity";
  event.type = "action";

  metadata::FxSpec masterFx;
  masterFx.id = "fx_master";
  masterFx.type = "gain";
  masterFx.params["gainDb"] = -2;
  event.fx.push_back(masterFx);

  metadata::ExtFxSpec masterExt;
  masterExt.id = "fx_ext";
  masterExt.vendor = "acme";
  masterExt.provider = "acme.tape";
  masterExt.params["drive"] = 0.4;
  event.extFx.push_back(masterExt);

  metadata::ParameterSpec eventParameter;
  eventParameter.id = "par_drive";
  eventParameter.name = "tapeDrive";
  eventParameter.defaultValue = 0.4;
  eventParameter.min = 0;
  eventParameter.max = 1;
  eventParameter.hasTarget = true;
  eventParameter.target.scope = "fx";
  eventParameter.target.groupId = "master";
  eventParameter.target.fxId = "fx_ext";
  eventParameter.target.providerParam = "drive";
  event.parameters.push_back(eventParameter);

  LayoutGroup group;
  group.id = "grp_body";
  group.name = "Body";
  group.gainDb = -3;
  group.pan = -0.25;

  metadata::FxSpec groupFx;
  groupFx.id = "fx_lp";
  groupFx.type = "lowpass";
  groupFx.params["cutoffHz"] = 800;
  group.fx.push_back(groupFx);

  metadata::ParameterSpec groupParameter;
  groupParameter.id = "par_body";
  groupParameter.name = "bodyGain";
  groupParameter.defaultValue = -3;
  groupParameter.min = -24;
  groupParameter.max = 6;
  groupParameter.hasTarget = true;
  groupParameter.target.scope = "group";
  groupParameter.target.groupId = "grp_body";
  groupParameter.target.property = "gainDb";
  group.parameters.push_back(groupParameter);

  LayoutLayer layer;
  layer.id = "lyr_body";
  layer.name = "Body layer";
  layer.mode = "audio";
  layer.gainDb = -1;
  LayoutVariation bodyVariation = variation("var_body", "body.wav", 0, 0, 2);
  bodyVariation.fadeInSec = 0.25;
  bodyVariation.fadeOutSec = 0.5;
  bodyVariation.fadeInShape = 0;
  bodyVariation.fadeOutShape = 1;
  layer.variations.push_back(bodyVariation);
  group.layers.push_back(layer);
  event.groups.push_back(group);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  CHECK(contains(json, "\"name\": \"bankDrive\""));
  CHECK(contains(json, "\"fx\": ["));
  CHECK(contains(json, "\"id\": \"fx_master\""));
  CHECK(contains(json, "\"type\": \"gain\""));
  CHECK(contains(json, "\"provider\": \"acme.tape\""));
  CHECK(contains(json, "\"providerParam\": \"drive\""));
  CHECK(contains(json, "\"name\": \"tapeDrive\""));
  CHECK(contains(json, "\"name\": \"bodyGain\""));
  CHECK(contains(json, "\"groups\": ["));
  CHECK(contains(json, "\"id\":\"grp_body\""));
  CHECK(contains(json, "\"gainDb\":-3"));
  CHECK(contains(json, "\"pan\":-0.25"));
  CHECK(contains(json, "\"id\": \"fx_lp\""));
  CHECK(contains(json, "\"type\": \"lowpass\""));
  CHECK(contains(json, "\"id\":\"lyr_body\""));
  CHECK(contains(json, "\"groupId\":\"grp_body\""));
  CHECK(contains(json, "\"fadeInSec\":0.25"));
  CHECK(contains(json, "\"fadeInShape\":0"));
  CHECK(contains(json, "\"fadeOutSec\":0.5"));
  CHECK(contains(json, "\"fadeOutShape\":1"));
}

void previewBankWritesVariationGroups() {
  LayoutBank bank;
  bank.id = "bank_groups";
  bank.name = "Groups Bank";

  LayoutEvent event;
  event.id = "evt_steps";
  event.name = "Footsteps";
  event.type = "action";

  LayoutLayer layer;
  layer.id = "lyr_steps";
  layer.name = "Steps";
  layer.mode = "playlist";
  layer.playlistMode = "shuffle";
  layer.playlistSelector = "surface";
  layer.playlistDefaultGroup = "gravel";
  LayoutVariation gravel = variation("var_gravel", "gravel.wav", 0, 0, 0.5);
  gravel.group = "gravel";
  LayoutVariation concrete = variation("var_concrete", "concrete.wav", 0, 0, 0.5);
  concrete.group = "concrete";
  layer.variations = {gravel, concrete};
  event.layers.push_back(layer);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  CHECK(contains(json, "\"selector\":\"surface\""));
  CHECK(contains(json, "\"defaultGroup\":\"gravel\""));
  CHECK(contains(json, "\"id\":\"var_gravel\",\"audio\":\"gravel.wav\",\"group\":\"gravel\""));
  CHECK(contains(json, "\"id\":\"var_concrete\",\"audio\":\"concrete.wav\",\"group\":\"concrete\""));
}

void sessionJsonEscapesWindowsPaths() {
  const std::string json = buildSessionJson(
      "C:\\Users\\rory\\Sprout\\preview-bank\\bank.json", "evt", "seg", true);

  CHECK(contains(json, "\"kind\": \"sprout-preview-session\""));
  CHECK(contains(json, "\"version\": 1"));
  CHECK(contains(json, "\"bankPath\": "
                        "\"C:\\\\Users\\\\rory\\\\Sprout\\\\preview-bank\\\\"
                        "bank.json\""));
  CHECK(contains(json, "\"eventId\": \"evt\""));
  CHECK(contains(json, "\"segmentId\": \"seg\""));
  CHECK(contains(json, "\"startPlaying\": true"));
}

}  // namespace

int main() {
  timelineBankNormalisesSegmentTimes();
  timelineBankAppliesPlayrate();
  actionBankKeepsPlaylistItems();
  previewBankWritesScatterLayers();
  actionScatterSpansPlacedItems();
  previewBankPreservesGroupsFxAndParameters();
  previewBankWritesVariationGroups();
  sessionJsonEscapesWindowsPaths();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d preview-session check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("preview-session checks passed\n");
  return 0;
}

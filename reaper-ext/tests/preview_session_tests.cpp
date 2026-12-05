#include <cstdio>
#include <string>

#include "preview_session_json.h"

namespace {

using sprout::layout::LayoutBank;
using sprout::layout::LayoutEvent;
using sprout::layout::LayoutLayer;
using sprout::layout::LayoutSegment;
using sprout::layout::LayoutVariation;
using sprout::preview_session::buildBankJson;
using sprout::preview_session::buildSessionJson;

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

  LayoutLayer layer;
  layer.id = "lyr_action";
  layer.name = "Variations";
  layer.mode = "playlist";
  layer.playlistMode = "shuffle";
  layer.avoidImmediateRepeat = false;
  layer.playlistCooldownSec = 2.5;
  LayoutVariation first = variation("var_a", "a.wav", 0, 0, 2.5);
  first.weight = 3;
  first.cooldownSec = 0.5;
  LayoutVariation second = variation("var_b", "b.wav", 0, 0, 1);
  layer.variations = {first, second};
  event.layers.push_back(layer);

  const std::string json =
      buildBankJson(bank, event, [](const std::string& path) { return path; });

  CHECK(contains(json, "\"type\": \"action\""));
  CHECK(contains(json, "\"duration\": 2.5"));
  CHECK(contains(json, "\"mode\":\"shuffle\""));
  CHECK(contains(json, "\"avoidImmediateRepeat\":false"));
  CHECK(contains(json, "\"cooldownSec\":2.5"));
  CHECK(contains(json, "\"items\":["));
  CHECK(contains(json, "\"id\":\"var_a\",\"audio\":\"a.wav\",\"weight\":3"));
  CHECK(contains(json, "\"cooldownSec\":0.5"));
  CHECK(contains(json, "\"id\":\"var_b\",\"audio\":\"b.wav\",\"weight\":1"));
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
  sessionJsonEscapesWindowsPaths();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d preview-session check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("preview-session checks passed\n");
  return 0;
}

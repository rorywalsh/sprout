#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "jsonparse.h"
#include "model/model.h"

namespace {

using sprout::model::Bank;
using sprout::model::Event;
using sprout::model::PlaylistMode;
using sprout::model::Rng;
using sprout::model::SelectionRequest;
using sprout::model::SelectionState;
using sprout::model::TransportEvent;
using Json = wdl_json_element;

int g_failures = 0;

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      g_failures += 1;                                                         \
    }                                                                          \
  } while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                         \
  do {                                                                                  \
    const double _a = (actual);                                                         \
    const double _e = (expected);                                                       \
    if (std::fabs(_a - _e) > (tolerance)) {                                             \
      std::fprintf(stderr, "FAIL %s:%d: %.9f != %.9f\n", __FILE__, __LINE__, _a, _e);   \
      g_failures += 1;                                                                  \
    }                                                                                   \
  } while (0)

std::string fixturePath(const std::string& relative) {
  return std::string(SPROUT_FIXTURES_DIR) + "/" + relative;
}

std::string examplePath(const std::string& relative) {
  return std::string(SPROUT_EXAMPLES_DIR) + "/" + relative;
}

std::string readFile(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

const Json* member(const Json* object, const char* name) {
  return object != nullptr ? object->get_item_by_name(name) : nullptr;
}

std::string stringValue(const Json* value, const std::string& fallback = {}) {
  if (value == nullptr) return fallback;
  const char* text = value->get_string_value();
  return text != nullptr ? std::string(text) : fallback;
}

double numberValue(const Json* value, double fallback) {
  if (value == nullptr || value->m_value == nullptr) return fallback;
  return std::atof(value->m_value);
}

int arraySize(const Json* value) {
  return value != nullptr && value->is_array() ? value->m_array->GetSize() : 0;
}

const Json* arrayItem(const Json* value, int index) {
  return value != nullptr && value->is_array() ? value->enum_item(index) : nullptr;
}

std::vector<std::string> readVariations(const std::string& path) {
  const std::string content = readFile(path);
  wdl_json_parser parser;
  Json* root = parser.parse(content.data(), static_cast<int>(content.size()));
  std::vector<std::string> ids;

  for (int index = 0; index < arraySize(root); index += 1) {
    const Json* entry = arrayItem(root, index);
    if (stringValue(member(entry, "type")) == "variation") {
      ids.push_back(stringValue(member(entry, "itemId")));
    }
  }

  parser.dispose_element(root);
  return ids;
}

struct ExpectedSpawn {
  double at = 0;
  std::string itemId;
  double pan = 0;
  double gainDb = 0;
  double pitchSemitones = 0;
};

std::vector<ExpectedSpawn> readSpawns(const std::string& path) {
  const std::string content = readFile(path);
  wdl_json_parser parser;
  Json* root = parser.parse(content.data(), static_cast<int>(content.size()));
  std::vector<ExpectedSpawn> spawns;

  for (int index = 0; index < arraySize(root); index += 1) {
    const Json* entry = arrayItem(root, index);
    if (stringValue(member(entry, "type")) != "spawn") continue;
    ExpectedSpawn spawn;
    spawn.at = numberValue(member(entry, "at"), 0);
    spawn.itemId = stringValue(member(entry, "itemId"));
    spawn.pan = numberValue(member(entry, "pan"), 0);
    spawn.gainDb = numberValue(member(entry, "gainDb"), 0);
    spawn.pitchSemitones = numberValue(member(entry, "pitchSemitones"), 0);
    spawns.push_back(spawn);
  }

  parser.dispose_element(root);
  return spawns;
}

const Event* eventById(const Bank& bank, const std::string& id) {
  for (const auto& event : bank.events) {
    if (event.id == id) return &event;
  }
  return nullptr;
}

TransportEvent transportOf(const Event& event) {
  return {event.duration, event.startSegmentId.value_or(""), event.segments};
}

void testBankLoading() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("action-cooldown/bank.json"), bank, error));
  CHECK(error.empty());
  CHECK(bank.bankId == "fixture_action_cooldown");
  CHECK(bank.events.size() == 1);
  CHECK(bank.events[0].layers.size() == 1);
  CHECK(bank.events[0].layers[0].playlist.has_value());
  CHECK(bank.events[0].layers[0].playlist->items.size() == 4);
  CHECK_NEAR(bank.events[0].layers[0].playlist->cooldownSec, 0.5, 1e-9);
}

void testSelectionMirrorsCooldownFixture() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("action-cooldown/bank.json"), bank, error));

  const Event& event = bank.events[0];
  const auto& playlist = *event.layers[0].playlist;
  const std::vector<std::string> expected =
      readVariations(fixturePath("action-cooldown/expected.json"));

  SelectionState state;
  Rng rng(9);  // fixture script seed
  std::vector<std::string> picks;
  std::vector<bool> overrides;

  for (int index = 0; index < 10; index += 1) {
    const double now = index * 0.1;
    const auto result = sprout::model::selectVariations(
        state,
        {&playlist.items, playlist.mode, playlist.avoidImmediateRepeat, playlist.cooldownSec, now},
        rng);
    state = result.state;
    CHECK(result.picks.size() == 1);
    picks.push_back(result.picks.front().id);
    overrides.push_back(result.cooldownOverridden);
  }

  CHECK(picks == expected);
  CHECK(!overrides[0] && !overrides[1] && !overrides[2] && !overrides[3]);
  CHECK(overrides[4] && overrides[5] && overrides[6]);
}

void testSelectionMirrorsShuffleFixture() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("action-shuffle-cycle/bank.json"), bank, error));

  const Event& event = bank.events[0];
  const auto& playlist = *event.layers[0].playlist;
  const std::vector<std::string> expected =
      readVariations(fixturePath("action-shuffle-cycle/expected.json"));

  SelectionState state;
  Rng rng(11);
  std::vector<std::string> picks;

  for (int index = 0; index < 12; index += 1) {
    const auto result = sprout::model::selectVariations(
        state,
        {&playlist.items, playlist.mode, playlist.avoidImmediateRepeat, playlist.cooldownSec,
         static_cast<double>(index)},
        rng);
    state = result.state;
    picks.push_back(result.picks.front().id);
  }

  CHECK(picks == expected);
}

void testScatterMirrorsFixture() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("scatter-seed/bank.json"), bank, error));

  const Event& event = bank.events[0];
  const auto& scatter = *event.layers[0].scatter;
  const std::vector<ExpectedSpawn> expected = readSpawns(fixturePath("scatter-seed/expected.json"));

  const auto plan = sprout::model::planScatter(
      {&scatter, event.id, event.layers[0].id, 0, 42, 0, 2, 0, scatter.spawnRate});

  CHECK(plan.spawns.size() == expected.size());
  CHECK(plan.spawns.size() == 15);

  for (std::size_t index = 0; index < plan.spawns.size() && index < expected.size(); index += 1) {
    CHECK_NEAR(plan.spawns[index].at, expected[index].at, 1e-6);
    CHECK(plan.spawns[index].itemId == expected[index].itemId);
    CHECK_NEAR(plan.spawns[index].pan, expected[index].pan, 1e-6);
    CHECK_NEAR(plan.spawns[index].gainDb, expected[index].gainDb, 1e-6);
    CHECK_NEAR(plan.spawns[index].pitchSemitones, expected[index].pitchSemitones, 1e-6);
  }
}

void testScatterPanSpread() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("scatter-pan-spread/bank.json"), bank, error));

  const Event& event = bank.events[0];
  const auto& scatter = *event.layers[0].scatter;
  const auto plan = sprout::model::planScatter(
      {&scatter, event.id, event.layers[0].id, 0, 3, 0, 5.1, 0, 20});

  CHECK(plan.spawns.size() == 100);
  for (const auto& spawn : plan.spawns) {
    CHECK(std::fabs(spawn.pan) <= 0.5);
    CHECK(spawn.itemId == "a");
    CHECK_NEAR(spawn.gainDb, 0, 1e-9);
  }
}

void testTransportLoop() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("timeline-loop/bank.json"), bank, error));

  const Event& event = bank.events[0];
  const TransportEvent value = transportOf(event);
  std::vector<sprout::model::TransportObservation> startObservations;
  const auto start = sprout::model::createTransport(value, 0, &startObservations);

  CHECK(start.segmentId.value_or("") == "a");
  CHECK(startObservations.size() == 1);

  const auto step = sprout::model::advanceTransport(start, value, 4.5);
  CHECK(step.observations.size() == 1);
  CHECK(step.observations[0].type == sprout::model::TransportObservationType::SegmentLoop);
  CHECK_NEAR(step.observations[0].at, 4.5, 1e-9);
  CHECK(step.state.pass == 1);
  CHECK_NEAR(sprout::model::transportPosition(step.state, 4.5), 0.5, 1e-9);
}

void testTransportJumpAndUnknown() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(fixturePath("timeline-jump/bank.json"), bank, error));

  const Event& event = bank.events[0];
  const TransportEvent value = transportOf(event);
  const auto start = sprout::model::createTransport(value, 0);

  const auto jumped = sprout::model::jumpTransport(start, value, "b", 1);
  CHECK(jumped.observations.size() == 2);
  CHECK(jumped.observations[0].type == sprout::model::TransportObservationType::Jump);
  CHECK(jumped.observations[1].type == sprout::model::TransportObservationType::SegmentEnter);
  CHECK_NEAR(sprout::model::transportPosition(jumped.state, 1), 4, 1e-9);

  const auto unknown = sprout::model::jumpTransport(start, value, "ghost", 2);
  CHECK(unknown.observations.size() == 1);
  CHECK(unknown.observations[0].type == sprout::model::TransportObservationType::Diagnostic);
  CHECK(unknown.observations[0].code == "JMP_UNKNOWN_SEGMENT");
  CHECK(unknown.state.segmentId.value_or("") == "a");
  CHECK(unknown.state.pass == start.pass);
}

void testPlaylistCooldownSpacing() {
  std::vector<sprout::model::PlaylistItem> items;
  sprout::model::PlaylistItem soft;
  soft.id = "soft";
  soft.weight = 2;
  items.push_back(soft);

  sprout::model::PlaylistItem medium;
  medium.id = "medium";
  medium.weight = 1;
  medium.cooldownSec = 1.5;
  items.push_back(medium);

  sprout::model::PlaylistItem hard;
  hard.id = "hard";
  hard.weight = 1;
  items.push_back(hard);

  constexpr double kLayerCooldown = 0.5;
  constexpr double kLoopDuration = 0.8;

  SelectionState state;
  Rng rng(42);
  std::map<std::string, double> lastPick;
  std::string previousPick;
  bool consecutiveMedium = false;
  bool immediateRepeat = false;

  for (int pass = 0; pass < 40; pass += 1) {
    const double now = pass * kLoopDuration;
    const auto result = sprout::model::selectVariations(
        state,
        {&items, PlaylistMode::Shuffle, true, kLayerCooldown, now}, rng);
    state = result.state;
    CHECK(result.picks.size() == 1);
    const auto& pick = result.picks.front();

    const auto previous = lastPick.find(pick.id);
    if (previous != lastPick.end()) {
      const double cooldown = pick.cooldownSec.value_or(kLayerCooldown);
      const double elapsed = now - previous->second;
      if (elapsed + 1e-9 < cooldown && !result.cooldownOverridden) {
        std::fprintf(stderr,
                     "FAIL cooldown: %s picked after %.3fs with %.3fs cooldown\n",
                     pick.id.c_str(), elapsed, cooldown);
        g_failures += 1;
      }
      if (pick.id == "medium" && elapsed < kLoopDuration - 1e-9) {
        consecutiveMedium = true;
      }
    }
    if (pick.id == previousPick) immediateRepeat = true;
    previousPick = pick.id;
    lastPick[pick.id] = now;
  }

  CHECK(!consecutiveMedium);
  CHECK(!immediateRepeat);
}

void testPlaylistRetriggerGap() {
  std::vector<sprout::model::PlaylistItem> items;
  sprout::model::PlaylistItem a;
  a.id = "a";
  items.push_back(a);
  sprout::model::PlaylistItem b;
  b.id = "b";
  items.push_back(b);

  SelectionState state;
  Rng rng(12);

  const auto first = sprout::model::selectVariations(
      state, {&items, PlaylistMode::RoundRobin, true, 0, 0, 1.0}, rng);
  CHECK(first.picks.size() == 1);
  CHECK(first.picks.front().id == "a");
  CHECK(!first.retriggerSkipped);

  const auto skipped = sprout::model::selectVariations(
      first.state, {&items, PlaylistMode::RoundRobin, true, 0, 0.5, 1.0}, rng);
  CHECK(skipped.picks.empty());
  CHECK(skipped.retriggerSkipped);
  CHECK(skipped.state.lastPlayAt.has_value());
  CHECK_NEAR(*skipped.state.lastPlayAt, 0, 1e-9);

  const auto third = sprout::model::selectVariations(
      skipped.state, {&items, PlaylistMode::RoundRobin, true, 0, 1.0, 1.0}, rng);
  CHECK(third.picks.size() == 1);
  CHECK(third.picks.front().id == "b");
  CHECK(!third.retriggerSkipped);
}

void testEnvelopeMirrorsExample() {
  Bank bank;
  std::string error;
  CHECK(sprout::model::loadBankFile(examplePath("envelope-timeline.bank.json"), bank, error));

  const Event& event = bank.events[0];
  CHECK(event.parameters.size() == 1);
  CHECK(event.parameters[0].envelope.has_value());

  const auto& envelope = *event.parameters[0].envelope;
  CHECK_NEAR(sprout::model::evaluateEnvelope(envelope, 0), 450, 1e-9);
  CHECK_NEAR(sprout::model::evaluateEnvelope(envelope, 4), 1800, 1e-9);
  CHECK_NEAR(sprout::model::evaluateEnvelope(envelope, 8), 6400, 1e-6);
  CHECK_NEAR(sprout::model::evaluateEnvelope(envelope, 12), 14000, 1e-9);
}

}  // namespace

int main() {
  testBankLoading();
  testSelectionMirrorsCooldownFixture();
  testSelectionMirrorsShuffleFixture();
  testScatterMirrorsFixture();
  testScatterPanSpread();
  testTransportLoop();
  testTransportJumpAndUnknown();
  testPlaylistCooldownSpacing();
  testPlaylistRetriggerGap();
  testEnvelopeMirrorsExample();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d model check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("model tests passed\n");
  return 0;
}

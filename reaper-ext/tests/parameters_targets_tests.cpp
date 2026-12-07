#include <cstdio>
#include <string>
#include <vector>

#include "parameters/targets.h"

namespace {

int g_failures = 0;

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      g_failures += 1;                                                         \
    }                                                                          \
  } while (0)

sprout::layout::LayoutEvent makeEvent() {
  sprout::layout::LayoutEvent event;
  event.name = "Test";

  sprout::layout::LayoutLayer mainLayer;
  mainLayer.id = "lyr_main";
  mainLayer.name = "Main";
  event.layers.push_back(mainLayer);

  sprout::layout::LayoutFx gain;
  gain.id = "fx_gain";
  gain.type = "gain";
  event.fx.push_back(gain);

  sprout::layout::LayoutExtFx tape;
  tape.id = "fx_tape";
  tape.vendor = "acme";
  tape.provider = "acme.tape";
  event.extFx.push_back(tape);

  sprout::layout::LayoutExtFx ghost;
  ghost.id = "fx_ghost";
  ghost.vendor = "ghost";
  ghost.provider = "missing.provider";
  event.extFx.push_back(ghost);

  sprout::layout::LayoutGroup group;
  group.id = "grp_far";
  group.name = "Far";
  sprout::layout::LayoutLayer soft;
  soft.id = "lyr_soft";
  soft.name = "Soft";
  group.layers.push_back(soft);
  sprout::layout::LayoutFx filter;
  filter.id = "fx_lp";
  filter.type = "lowpass";
  group.fx.push_back(filter);
  sprout::layout::LayoutExtFx unavailable;
  unavailable.id = "fx_unavailable";
  unavailable.vendor = "unavail";
  unavailable.provider = "unavail.effect";
  group.extFx.push_back(unavailable);
  event.groups.push_back(group);

  return event;
}

sprout::providers::Catalog makeCatalog() {
  sprout::providers::Catalog catalog;

  sprout::providers::Provider tape;
  tape.id = "acme.tape";
  tape.name = "Acme Tape";
  tape.kind = "effect";
  tape.version = "1.2.0";
  tape.abiVersion = 1;
  tape.platformBinary = true;
  tape.parameters = {{"drive", "Drive", 0.4}, {"tone", "Tone", 0.5}};
  catalog.providers.emplace(tape.id, tape);

  sprout::providers::Provider unavailable;
  unavailable.id = "unavail.effect";
  unavailable.name = "Unavailable";
  unavailable.kind = "effect";
  unavailable.version = "1.0.0";
  unavailable.abiVersion = 1;
  unavailable.platformBinary = false;
  unavailable.parameters = {{"amount", "Amount", 0.5}};
  catalog.providers.emplace(unavailable.id, unavailable);

  return catalog;
}

const sprout::parameters::InstanceOption* findInstance(
    const std::vector<sprout::parameters::InstanceOption>& options,
    const std::string& fxId) {
  for (const auto& option : options) {
    if (option.fxId == fxId) return &option;
  }
  return nullptr;
}

void testEventInstances() {
  const sprout::providers::Catalog catalog = makeCatalog();
  const std::vector<sprout::parameters::InstanceOption> options =
      sprout::parameters::eventInstances(makeEvent(), catalog);

  // event + event FX + event provider FX (2) + event layer + group +
  // group layer + group FX + group provider FX
  CHECK(options.size() == 9);
  CHECK(options[0].kind == sprout::parameters::InstanceKind::Event);
  CHECK(options[0].scope == "event");

  const auto* tape = findInstance(options, "fx_tape");
  CHECK(tape != nullptr);
  if (tape != nullptr) {
    CHECK(tape->kind == sprout::parameters::InstanceKind::ProviderFx);
    CHECK(tape->scope == "fx");
    CHECK(tape->groupId == "master");
    CHECK(tape->providerId == "acme.tape");
    CHECK(!tape->providerMissing);
    CHECK(!tape->providerUnavailable);
    CHECK(sprout::parameters::providerParameters(*tape, catalog).size() == 2);
  }

  const auto* ghost = findInstance(options, "fx_ghost");
  CHECK(ghost != nullptr);
  if (ghost != nullptr) {
    CHECK(ghost->providerMissing);
    CHECK(sprout::parameters::providerParameters(*ghost, catalog).empty());
  }

  const auto* unavailable = findInstance(options, "fx_unavailable");
  CHECK(unavailable != nullptr);
  if (unavailable != nullptr) {
    CHECK(!unavailable->providerMissing);
    CHECK(unavailable->providerUnavailable);
  }

  const auto* filter = findInstance(options, "fx_lp");
  CHECK(filter != nullptr);
  if (filter != nullptr) {
    CHECK(filter->kind == sprout::parameters::InstanceKind::StandardFx);
    CHECK(filter->groupId == "grp_far");
    CHECK(sprout::parameters::propertiesFor(*filter).size() == 2);
  }
}

void testPropertiesAndNames() {
  sprout::parameters::InstanceOption event;
  event.kind = sprout::parameters::InstanceKind::Event;
  CHECK(sprout::parameters::propertiesFor(event).size() == 3);

  sprout::parameters::InstanceOption layer;
  layer.kind = sprout::parameters::InstanceKind::Layer;
  CHECK(sprout::parameters::propertiesFor(layer).size() == 4);

  sprout::parameters::InstanceOption provider;
  provider.kind = sprout::parameters::InstanceKind::ProviderFx;
  provider.providerId = "acme.tape";
  CHECK(sprout::parameters::propertiesFor(provider).empty());
  CHECK(sprout::parameters::suggestName(provider, "drive") ==
        "acme_tape_drive");
  CHECK(sprout::parameters::suggestName(provider, "drive", 1) ==
        "acme_tape_drive_2");
  CHECK(sprout::parameters::suggestName(layer, "spawnRate") ==
        "layer_spawnRate");

  sprout::parameters::InstanceOption bank;
  bank.kind = sprout::parameters::InstanceKind::Bank;
  bank.scope = "bank";
  const std::vector<sprout::parameters::PropertyOption> bankProperties =
      sprout::parameters::propertiesFor(bank);
  CHECK(bankProperties.size() == 1);
  CHECK(bankProperties[0].name == "reverbSend");
}

}  // namespace

int main() {
  testEventInstances();
  testPropertiesAndNames();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d parameter target check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("parameter target tests passed\n");
  return 0;
}

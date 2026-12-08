#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "Engine.h"

namespace {

int failures = 0;

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      failures += 1;                                                           \
    }                                                                          \
  } while (0)

float peak(const float* samples, int count) {
  float value = 0;
  for (int index = 0; index < count; index += 1) {
    value = std::max(value, std::fabs(samples[index]));
  }
  return value;
}

}  // namespace

int main() {
  std::shared_ptr<sprout::preview::BankAudio> bank;
  std::string error;
  CHECK(sprout::preview::loadBankAudio(SPROUT_FIXTURE_DIR, bank, error));
  CHECK(error.empty());
  CHECK(bank != nullptr);
  if (bank != nullptr) {
    CHECK(bank->segments.size() == 4);
    CHECK(bank->layers.size() == 1);
    CHECK(bank->layers[0].sampleRate == 48000);
    CHECK(bank->layers[0].channels == 1);
    CHECK(std::fabs(bank->duration() - 20.0) < 0.01);
    CHECK(std::fabs(bank->defaultCrossfadeSec - 2.0) < 0.001);
    CHECK(bank->startSegmentId == "seg_a");
  }

  sprout::preview::PreviewEngine engine;
  engine.prepare(48000);
  CHECK(engine.loadBundle(SPROUT_FIXTURE_DIR, error));
  CHECK(error.empty());

  const auto initial = engine.statusJson();
  CHECK(initial.value("loaded", false));
  CHECK(initial.value("event", "") == "Pitches");
  CHECK(initial.value("segments", nlohmann::json::array()).size() == 4);

  float left[256] = {};
  float right[256] = {};
  float* outputs[2] = {left, right};

  engine.start();
  engine.render(outputs, 256);
  CHECK(peak(left, 256) > 0.001f);
  CHECK(peak(right, 256) > 0.001f);

  engine.jump("seg_c");
  engine.render(outputs, 256);
  CHECK(peak(left, 256) > 0.001f);

  engine.stop();
  engine.render(outputs, 256);
  CHECK(peak(left, 256) < 0.0001f);

  // Session handoff can request a specific start segment.
  engine.start("seg_c");
  engine.render(outputs, 256);
  CHECK(peak(left, 256) > 0.001f);
  CHECK(engine.statusJson().value("activeSegment", "") == "seg_c");

  // Ogg Vorbis stems at mixed sample rates are decoded and mixed together.
  std::shared_ptr<sprout::preview::BankAudio> stems;
  error.clear();
  CHECK(sprout::preview::loadBankAudio(SPROUT_MUSIC_FIXTURE_DIR, stems, error));
  CHECK(error.empty());
  CHECK(stems != nullptr);
  if (stems != nullptr) {
    CHECK(stems->layers.size() == 4);
    CHECK(stems->segments.size() == 1);
    CHECK(stems->layers[0].sampleRate == 48000);
    CHECK(stems->layers[1].sampleRate == 44100);
    CHECK(stems->duration() >= 16.0);

    sprout::preview::PreviewEngine stemEngine;
    stemEngine.prepare(48000);
    CHECK(stemEngine.loadBundle(SPROUT_MUSIC_FIXTURE_DIR, error));
    CHECK(error.empty());
    float stemLeft[256] = {};
    float stemRight[256] = {};
    float* stemOutputs[2] = {stemLeft, stemRight};
    stemEngine.start();
    float bestLeft = 0;
    float bestRight = 0;
    for (int block = 0; block < 20; block += 1) {
      stemEngine.render(stemOutputs, 256);
      bestLeft = std::max(bestLeft, peak(stemLeft, 256));
      bestRight = std::max(bestRight, peak(stemRight, 256));
    }
    CHECK(bestLeft > 0.001f);
    CHECK(bestRight > 0.001f);
  }

  // Variation pools: one trigger selects one variation; action events are
  // one-shots, and concurrent mode stacks every variation.
  std::shared_ptr<sprout::preview::BankAudio> pool;
  error.clear();
  CHECK(sprout::preview::loadBankAudio(SPROUT_PLAYLIST_FIXTURE_DIR, pool, error));
  CHECK(error.empty());
  if (pool != nullptr) {
    CHECK(pool->layers.size() == 1);
    CHECK(pool->layers[0].variations.size() == 3);
    CHECK(pool->layers[0].playlistMode == "round_robin");
    CHECK(pool->segments.size() == 1);
    CHECK(!pool->segments[0].loop);
  }

  sprout::preview::PreviewEngine poolEngine;
  poolEngine.prepare(48000);
  CHECK(poolEngine.loadBundle(SPROUT_PLAYLIST_FIXTURE_DIR, error));
  CHECK(error.empty());
  float poolLeft[256] = {};
  float poolRight[256] = {};
  float* poolOutputs[2] = {poolLeft, poolRight};
  poolEngine.start();
  poolEngine.render(poolOutputs, 256);
  const float poolPeak = peak(poolLeft, 256);
  CHECK(poolPeak > 0.001f);

  const auto poolStatus = poolEngine.statusJson();
  CHECK(poolStatus.value("playing", false));
  CHECK(poolStatus.contains("variations"));
  if (poolStatus.contains("variations") &&
      !poolStatus["variations"].empty()) {
    const auto& entry = poolStatus["variations"][0];
    CHECK(entry.value("mode", "") == "round_robin");
    CHECK(entry.contains("items") && entry["items"].is_array() &&
          !entry["items"].empty());
    if (entry.contains("items") && !entry["items"].empty()) {
      const std::string id = entry["items"][0].value("id", "");
      CHECK(id == "a" || id == "b" || id == "c");
    }
  }

  // One-shot action: after the variation has finished, the output is silent.
  for (int block = 0; block < 200; block += 1) {
    poolEngine.render(poolOutputs, 256);
  }
  CHECK(peak(poolLeft, 256) < 0.0001f);

  // Event retrigger cooldown: a second trigger inside the window is rejected.
  std::shared_ptr<sprout::preview::BankAudio> cooldownBank;
  error.clear();
  CHECK(sprout::preview::loadBankAudio(SPROUT_COOLDOWN_FIXTURE_DIR, cooldownBank,
                                       error));
  CHECK(error.empty());
  if (cooldownBank != nullptr) {
    CHECK(cooldownBank->type == "action");
    CHECK(std::fabs(cooldownBank->cooldownSec - 0.5) < 1e-9);

    sprout::preview::PreviewEngine cooldownEngine;
    cooldownEngine.prepare(48000);
    CHECK(cooldownEngine.loadBundle(SPROUT_COOLDOWN_FIXTURE_DIR, error));
    float cooldownLeft[256] = {};
    float cooldownRight[256] = {};
    float* cooldownOutputs[2] = {cooldownLeft, cooldownRight};

    cooldownEngine.start();
    cooldownEngine.render(cooldownOutputs, 256);
    CHECK(!cooldownEngine.statusJson().value("triggerRejected", true));

    cooldownEngine.start();
    cooldownEngine.render(cooldownOutputs, 256);
    CHECK(cooldownEngine.statusJson().value("triggerRejected", false));
    CHECK(cooldownEngine.statusJson().value("cooldownRemaining", 0.0) > 0.0);

    for (int block = 0; block < 100; block += 1) {
      cooldownEngine.render(cooldownOutputs, 256);
    }
    cooldownEngine.start();
    cooldownEngine.render(cooldownOutputs, 256);
    CHECK(!cooldownEngine.statusJson().value("triggerRejected", true));
  }

  // Scatter layers spawn pool items across the layer span instead of playing
  // one variation per trigger. The schedule is deterministic for a given event
  // and layer, so two engines started together produce identical output.
  std::shared_ptr<sprout::preview::BankAudio> scatter;
  error.clear();
  CHECK(sprout::preview::loadBankAudio(SPROUT_SCATTER_FIXTURE_DIR, scatter,
                                       error));
  CHECK(error.empty());
  if (scatter != nullptr) {
    CHECK(scatter->layers.size() == 1);
    CHECK(scatter->layers[0].scatter);
    CHECK(scatter->layers[0].variations.size() == 3);
    CHECK(std::fabs(scatter->layers[0].scatterDuration - 2.0) < 1e-9);
    CHECK(std::fabs(scatter->layers[0].scatterSpawnRate - 8.0) < 1e-9);

    sprout::preview::PreviewEngine scatterEngine;
    scatterEngine.prepare(48000);
    CHECK(scatterEngine.loadBundle(SPROUT_SCATTER_FIXTURE_DIR, error));
    CHECK(error.empty());

    sprout::preview::PreviewEngine scatterTwin;
    scatterTwin.prepare(48000);
    CHECK(scatterTwin.loadBundle(SPROUT_SCATTER_FIXTURE_DIR, error));

    float scatterLeft[256] = {};
    float scatterRight[256] = {};
    float scatterTwinLeft[256] = {};
    float scatterTwinRight[256] = {};
    float* scatterOutputs[2] = {scatterLeft, scatterRight};
    float* scatterTwinOutputs[2] = {scatterTwinLeft, scatterTwinRight};

    scatterEngine.start();
    scatterTwin.start();
    // Before the first spawn interval elapses the layer is silent.
    scatterEngine.render(scatterOutputs, 256);
    scatterTwin.render(scatterTwinOutputs, 256);
    CHECK(peak(scatterLeft, 256) < 0.0001f);

    float scatterPeak = 0;
    bool deterministic = true;
    for (int block = 0; block < 40; block += 1) {
      scatterEngine.render(scatterOutputs, 256);
      scatterTwin.render(scatterTwinOutputs, 256);
      scatterPeak = std::max(scatterPeak, peak(scatterLeft, 256));
      for (int frame = 0; frame < 256; frame += 1) {
        if (std::fabs(scatterLeft[frame] - scatterTwinLeft[frame]) > 1e-6f ||
            std::fabs(scatterRight[frame] - scatterTwinRight[frame]) > 1e-6f) {
          deterministic = false;
        }
      }
    }
    CHECK(scatterPeak > 0.001f);
    CHECK(deterministic);

    const auto scatterStatus = scatterEngine.statusJson();
    CHECK(scatterStatus.contains("variations") &&
          !scatterStatus["variations"].empty());
    if (scatterStatus.contains("variations") &&
        !scatterStatus["variations"].empty()) {
      const auto& entry = scatterStatus["variations"][0];
      CHECK(entry.value("mode", "") == "scatter");
      CHECK(entry.contains("items") && entry["items"].is_array() &&
            !entry["items"].empty());
    }

    // Action scatter ends at the layer span (2 s).
    for (int block = 0; block < 400; block += 1) {
      scatterEngine.render(scatterOutputs, 256);
    }
    CHECK(peak(scatterLeft, 256) < 0.0001f);
  }

  std::shared_ptr<sprout::preview::BankAudio> concurrent;
  error.clear();
  CHECK(sprout::preview::loadBankAudio(SPROUT_CONCURRENT_FIXTURE_DIR, concurrent,
                                      error));
  CHECK(error.empty());
  if (concurrent != nullptr) {
    CHECK(concurrent->layers.size() == 1);
    CHECK(concurrent->layers[0].variations.size() == 3);
    CHECK(concurrent->layers[0].playlistMode == "concurrent");

    sprout::preview::PreviewEngine concurrentEngine;
    concurrentEngine.prepare(48000);
    CHECK(concurrentEngine.loadBundle(SPROUT_CONCURRENT_FIXTURE_DIR, error));
    CHECK(error.empty());
    float concurrentLeft[256] = {};
    float concurrentRight[256] = {};
    float* concurrentOutputs[2] = {concurrentLeft, concurrentRight};
    concurrentEngine.start();
    concurrentEngine.render(concurrentOutputs, 256);
    CHECK(peak(concurrentLeft, 256) > poolPeak * 1.5f);
  }

  if (failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("sprout preview runtime tests passed\n");
  return 0;
}

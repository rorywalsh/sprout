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

  if (failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("sprout preview runtime tests passed\n");
  return 0;
}

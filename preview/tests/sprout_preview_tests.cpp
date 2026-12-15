#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "Engine.h"
#include "Wav.h"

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

    // Advance into the spawn stream so several pool items overlap.
    for (int block = 0; block < 120; block += 1) {
      scatterEngine.render(scatterOutputs, 256);
    }

    const auto scatterStatus = scatterEngine.statusJson();
    CHECK(scatterStatus.contains("variations") &&
          !scatterStatus["variations"].empty());
    if (scatterStatus.contains("variations") &&
        !scatterStatus["variations"].empty()) {
      const auto& entry = scatterStatus["variations"][0];
      CHECK(entry.value("mode", "") == "scatter");
      CHECK(entry.contains("items") && entry["items"].is_array() &&
            entry["items"].size() >= 2);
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

  // Per-item playlist gain is applied in preview.
  const auto gainDir =
      std::filesystem::temp_directory_path() / "sprout-preview-gain-tests";
  std::error_code gainError;
  std::filesystem::remove_all(gainDir, gainError);
  std::filesystem::create_directories(gainDir, gainError);
  CHECK(!gainError);
  std::filesystem::copy_file(
      std::filesystem::path(SPROUT_PLAYLIST_FIXTURE_DIR) / "audio" / "tone.ogg",
      gainDir / "tone.ogg", std::filesystem::copy_options::overwrite_existing,
      gainError);
  CHECK(!gainError);

  const auto writeBank = [&](const std::string& name, double gainDb) {
    std::ofstream out(gainDir / name);
    out << "{\"schemaVersion\":\"2.1.0\",\"bankId\":\"gain\",\"name\":\"Gain\","
           "\"events\":[{\"id\":\"evt\",\"name\":\"Gain\",\"type\":\"action\","
           "\"layers\":[{\"id\":\"lyr\",\"playlist\":{\"mode\":\"random\","
           "\"items\":[{\"id\":\"a\",\"audio\":\"tone.ogg\",\"gainDb\":"
        << gainDb << "}]}}]}]}";
  };
  writeBank("neutral.json", 0);
  writeBank("quiet.json", -96);

  const auto measure = [&](const std::string& name) {
    sprout::preview::PreviewEngine gainEngine;
    gainEngine.prepare(48000);
    std::string gainErrorText;
    CHECK(gainEngine.loadBundle((gainDir / name).string(), gainErrorText));
    CHECK(gainErrorText.empty());
    float gainLeft[256] = {};
    float gainRight[256] = {};
    float* gainOutputs[2] = {gainLeft, gainRight};
    gainEngine.start();
    gainEngine.render(gainOutputs, 256);
    return peak(gainLeft, 256);
  };
  const float neutralPeak = measure("neutral.json");
  const float quietPeak = measure("quiet.json");
  CHECK(neutralPeak > 0.001f);
  CHECK(quietPeak < neutralPeak * 0.001f);

  // Live fader mirror changes gain without reloading the bank.
  {
    sprout::preview::PreviewEngine liveEngine;
    liveEngine.prepare(48000);
    std::string liveError;
    CHECK(liveEngine.loadBundle(SPROUT_PLAYLIST_FIXTURE_DIR, liveError));
    CHECK(liveError.empty());
    float liveLeft[256] = {};
    float liveRight[256] = {};
    float* liveOutputs[2] = {liveLeft, liveRight};
    liveEngine.start();
    liveEngine.render(liveOutputs, 256);
    const float livePeak = peak(liveLeft, 256);
    CHECK(livePeak > 0.001f);

    const nlohmann::json mix = {
        {"kind", "sprout-preview-live"},
        {"eventId", "evt_play"},
        {"layers", {{{"id", "lyr"}, {"gainDb", -96.0}}}}};
    CHECK(liveEngine.applyLiveMix(mix));
    liveEngine.render(liveOutputs, 256);
    CHECK(peak(liveLeft, 256) < livePeak * 0.001f);

    // A live snapshot for another event must not leak into this bank.
    const nlohmann::json stale = {
        {"eventId", "evt_other"},
        {"layers", {{{"id", "lyr"}, {"gainDb", 0.0}}}}};
    CHECK(!liveEngine.applyLiveMix(stale));
    liveEngine.render(liveOutputs, 256);
    CHECK(peak(liveLeft, 256) < livePeak * 0.001f);
  }

  // Live item-gain overrides silence a concurrent playlist without reload.
  {
    sprout::preview::PreviewEngine itemEngine;
    itemEngine.prepare(48000);
    std::string itemError;
    CHECK(itemEngine.loadBundle(SPROUT_CONCURRENT_FIXTURE_DIR, itemError));
    CHECK(itemError.empty());
    float itemLeft[256] = {};
    float itemRight[256] = {};
    float* itemOutputs[2] = {itemLeft, itemRight};
    itemEngine.start();
    itemEngine.render(itemOutputs, 256);
    const float itemPeak = peak(itemLeft, 256);
    CHECK(itemPeak > 0.001f);

    nlohmann::json mix;
    mix["eventId"] = "evt_play";
    nlohmann::json layer;
    layer["id"] = "lyr";
    layer["items"] = nlohmann::json::array();
    for (const char* id : {"a", "b", "c"}) {
      layer["items"].push_back({{"id", id}, {"gainDb", -96.0}});
    }
    mix["layers"].push_back(layer);
    CHECK(itemEngine.applyLiveMix(mix));
    itemEngine.render(itemOutputs, 256);
    CHECK(peak(itemLeft, 256) < itemPeak * 0.001f);
  }

  // Item fade-in/out is applied by the preview over the variation.
  {
    std::ofstream out(gainDir / "fade.json");
    out << "{\"schemaVersion\":\"2.1.0\",\"bankId\":\"fade\",\"name\":\"Fade\","
           "\"events\":[{\"id\":\"evt\",\"name\":\"Fade\",\"type\":\"action\","
           "\"layers\":[{\"id\":\"lyr\",\"playlist\":{\"mode\":\"random\","
           "\"items\":[{\"id\":\"a\",\"audio\":\"tone.ogg\","
           "\"fadeInSec\":0.4,\"fadeOutSec\":0.4}]}}]}]}";
    out.close();

    sprout::preview::PreviewEngine fadeEngine;
    fadeEngine.prepare(48000);
    std::string fadeError;
    CHECK(fadeEngine.loadBundle((gainDir / "fade.json").string(), fadeError));
    CHECK(fadeError.empty());
    float fadeLeft[256] = {};
    float fadeRight[256] = {};
    float* fadeOutputs[2] = {fadeLeft, fadeRight};
    fadeEngine.start();
    fadeEngine.render(fadeOutputs, 256);
    CHECK(peak(fadeLeft, 256) < 0.01f);

    float middlePeak = 0;
    for (int block = 0; block < 90; block += 1) {
      fadeEngine.render(fadeOutputs, 256);
      middlePeak = std::max(middlePeak, peak(fadeLeft, 256));
    }
    CHECK(middlePeak > 0.001f);

    // ~0.9 s into a 1 s tone the fade-out should be well down.
    for (int block = 0; block < 78; block += 1) {
      fadeEngine.render(fadeOutputs, 256);
    }
    CHECK(peak(fadeLeft, 256) < middlePeak * 0.25f);
  }

  // A single-file audio layer is listed as a playing source, not a pool.
  {
    std::ofstream out(gainDir / "audio-bed.json");
    out << "{\"schemaVersion\":\"2.1.0\",\"bankId\":\"bed\",\"name\":\"Bed\","
           "\"events\":[{\"id\":\"evt_bed\",\"name\":\"Bed\",\"type\":\"action\","
           "\"layers\":[{\"id\":\"lyr_bed\",\"name\":\"Street Bed\","
           "\"audio\":\"tone.ogg\"}]}]}";
    out.close();

    sprout::preview::PreviewEngine bedEngine;
    bedEngine.prepare(48000);
    std::string bedError;
    CHECK(bedEngine.loadBundle((gainDir / "audio-bed.json").string(), bedError));
    CHECK(bedError.empty());
    float bedLeft[256] = {};
    float bedRight[256] = {};
    float* bedOutputs[2] = {bedLeft, bedRight};
    bedEngine.start();
    bedEngine.render(bedOutputs, 256);

    const auto bedStatus = bedEngine.statusJson();
    bool foundBed = false;
    for (const auto& entry : bedStatus["variations"]) {
      if (entry.value("mode", "") != "audio") continue;
      const auto items = entry["items"];
      if (items.is_array() && !items.empty()) {
        foundBed = entry.value("playing", false) &&
                   items[0].value("name", "") == "Street Bed";
      }
    }
    CHECK(foundBed);
  }

  // Named variation groups pick items through trigger selector arguments and
  // fall back to the default group (PLA-8…PLA-11).
  {
    std::ofstream out(gainDir / "groups.json");
    out << "{\"schemaVersion\":\"2.1.0\",\"bankId\":\"groups\",\"name\":\"Groups\","
           "\"events\":[{\"id\":\"evt\",\"name\":\"Groups\",\"type\":\"action\","
           "\"layers\":[{\"id\":\"lyr\",\"playlist\":{\"mode\":\"round_robin\","
           "\"selector\":\"surface\",\"defaultGroup\":\"gravel\","
           "\"items\":[{\"id\":\"g1\",\"audio\":\"tone.ogg\",\"group\":\"gravel\"},"
           "{\"id\":\"c1\",\"audio\":\"tone.ogg\",\"group\":\"concrete\"}]}}]}]}";
    out.close();

    sprout::preview::PreviewEngine groupEngine;
    groupEngine.prepare(48000);
    std::string groupError;
    CHECK(groupEngine.loadBundle((gainDir / "groups.json").string(), groupError));
    CHECK(groupError.empty());
    float groupLeft[256] = {};
    float groupRight[256] = {};
    float* groupOutputs[2] = {groupLeft, groupRight};
    const auto selectedItem = [&groupEngine]() {
      const auto status = groupEngine.statusJson();
      for (const auto& entry : status["variations"]) {
        if (entry.value("id", "") != "lyr") continue;
        const auto items = entry["items"];
        if (items.is_array() && !items.empty()) return items[0].value("id", "");
      }
      return std::string();
    };

    groupEngine.start();
    groupEngine.render(groupOutputs, 256);
    CHECK(selectedItem() == "g1");
    auto groupStatus = groupEngine.statusJson();
    CHECK(groupStatus["selectors"].size() == 1);
    CHECK(groupStatus["selectors"][0].value("name", "") == "surface");
    CHECK(groupStatus["selectors"][0].value("selected", "") == "gravel");

    CHECK(groupEngine.setSelector("surface", "concrete"));
    groupEngine.start();
    groupEngine.render(groupOutputs, 256);
    CHECK(selectedItem() == "c1");

    groupEngine.setSelector("surface", "metal");
    groupEngine.start();
    groupEngine.render(groupOutputs, 256);
    CHECK(selectedItem() == "g1");
  }

  // 24-bit PCM written as WAVE_FORMAT_EXTENSIBLE is accepted and decoded.
  {
    const auto wavDir =
        std::filesystem::temp_directory_path() / "sprout-preview-wav-tests";
    std::error_code wavError;
    std::filesystem::create_directories(wavDir, wavError);
    CHECK(!wavError);
    const auto wavPath = wavDir / "extensible-24.wav";

    std::vector<unsigned char> wav;
    const auto u16 = [&wav](std::uint16_t value) {
      wav.push_back(static_cast<unsigned char>(value & 0xFF));
      wav.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
    };
    const auto u32 = [&wav](std::uint32_t value) {
      for (int shift = 0; shift < 32; shift += 8) {
        wav.push_back(static_cast<unsigned char>((value >> shift) & 0xFF));
      }
    };
    const auto tag = [&wav](const char* text) {
      for (int index = 0; index < 4; index += 1) {
        wav.push_back(static_cast<unsigned char>(text[index]));
      }
    };

    // Two mono 24-bit frames: full scale positive, half scale negative.
    const unsigned char pcm[6] = {0xFF, 0xFF, 0x7F, 0x00, 0x00, 0xC0};
    tag("RIFF");
    u32(static_cast<std::uint32_t>(4 + 8 + 40 + 8 + sizeof(pcm)));
    tag("WAVE");
    tag("fmt ");
    u32(40);
    u16(0xFFFE);  // WAVE_FORMAT_EXTENSIBLE
    u16(1);
    u32(48000);
    u32(48000 * 3);
    u16(3);
    u16(24);
    u16(22);
    u16(24);      // valid bits
    u32(4);       // front centre
    u16(1);       // PCM sub-format GUID: 00000001-0000-0010-8000-00AA00389B71
    u16(0);
    for (const unsigned char guidByte :
         {0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}) {
      wav.push_back(guidByte);
    }
    tag("data");
    u32(sizeof(pcm));
    wav.insert(wav.end(), pcm, pcm + sizeof(pcm));

    std::ofstream out(wavPath, std::ios::binary);
    out.write(reinterpret_cast<const char*>(wav.data()),
              static_cast<std::streamsize>(wav.size()));
    out.close();

    sprout::preview::WavData parsed;
    std::string wavErrorText;
    CHECK(sprout::preview::readWav(wavPath.string(), parsed, wavErrorText));
    CHECK(wavErrorText.empty());
    CHECK(parsed.channels == 1);
    CHECK(parsed.sampleRate == 48000);
    CHECK(parsed.samples.size() == 2);
    CHECK(parsed.samples.size() == 2 && parsed.samples[0] > 0.99f);
    CHECK(parsed.samples.size() == 2 && parsed.samples[1] < -0.49f);
  }

  if (failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("sprout preview runtime tests passed\n");
  return 0;
}

// T100 — provider FX and runtime parameters in the preview engine.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <nlohmann/json.hpp>

#include "Engine.h"
#include "audio/StandardFx.h"
#include "provider/ProviderRegistry.h"
#include "provider/Sha256.h"

namespace fs = std::filesystem;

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

void testStandardFx() {
  std::string error;
  sprout::preview::StandardFx gain;
  CHECK(gain.prepare("gain", {{"gainDb", -6.0}}, 48000, 256, error));
  float left[256];
  float right[256];
  std::fill(std::begin(left), std::end(left), 1.0f);
  std::fill(std::begin(right), std::end(right), 1.0f);
  gain.process(left, right, 256);
  CHECK(std::fabs(left[0] - 0.501187f) < 0.001f);
  CHECK(std::fabs(right[255] - 0.501187f) < 0.001f);

  sprout::preview::StandardFx lowPass;
  CHECK(lowPass.prepare("lowpass", {{"cutoffHz", 500.0}, {"q", 0.707}}, 48000,
                        256, error));
  double phase = 0;
  const double step = 2.0 * 3.14159265358979323846 * 5000.0 / 48000.0;
  double sum = 0;
  for (int block = 0; block < 20; block += 1) {
    for (int frame = 0; frame < 256; frame += 1) {
      left[frame] = (float)std::sin(phase);
      right[frame] = left[frame];
      phase += step;
    }
    lowPass.process(left, right, 256);
    if (block == 19) {
      for (int frame = 0; frame < 256; frame += 1) {
        sum += left[frame] * left[frame];
      }
    }
  }
  const double rms = std::sqrt(sum / 256.0);
  CHECK(rms < 0.1);

  sprout::preview::StandardFx highPass;
  CHECK(highPass.prepare("highpass", {{"cutoffHz", 500.0}, {"q", 0.707}},
                         48000, 256, error));
  phase = 0;
  const double lowStep = 2.0 * 3.14159265358979323846 * 50.0 / 48000.0;
  sum = 0;
  for (int block = 0; block < 20; block += 1) {
    for (int frame = 0; frame < 256; frame += 1) {
      left[frame] = (float)std::sin(phase);
      right[frame] = left[frame];
      phase += lowStep;
    }
    highPass.process(left, right, 256);
    if (block == 19) {
      for (int frame = 0; frame < 256; frame += 1) {
        sum += left[frame] * left[frame];
      }
    }
  }
  const double lowRms = std::sqrt(sum / 256.0);
  CHECK(lowRms < 0.1);
}

}  // namespace

int main() {
  testStandardFx();

  const fs::path directory =
      fs::temp_directory_path() / "sprout-preview-fx-tests";
  std::error_code code;
  fs::remove_all(directory, code);
  fs::create_directories(directory / "bank" / "audio");
  fs::create_directories(directory / "providers" / "test-gain");

  fs::copy_file(fs::path(SPROUT_FIXTURE_DIR) / "audio" / "pitches.wav",
                directory / "bank" / "audio" / "pitches.wav",
                fs::copy_options::overwrite_existing);

  const fs::path providerLibrary = SPROUT_TEST_PROVIDER_LIBRARY;
  const fs::path providerBinary =
      directory / "providers" / "test-gain" / providerLibrary.filename();
  fs::copy_file(providerLibrary, providerBinary, fs::copy_options::overwrite_existing);

  std::string hashError;
  const std::string hash = sprout::preview::sha256File(providerBinary, hashError);
  CHECK(hashError.empty());
  {
    nlohmann::json manifest;
    manifest["schemaVersion"] = "1.0.0";
    manifest["id"] = "test.gain";
    manifest["name"] = "Test Gain";
    manifest["kind"] = "effect";
    manifest["version"] = "1.0.0";
    manifest["abiVersion"] = 1;
    manifest["binaries"] = nlohmann::json::array();
    manifest["binaries"].push_back(
        {{"platform", sprout::preview::providerPlatform()},
         {"path", providerBinary.filename().string()},
         {"hash", "sha256:" + hash}});
    manifest["channels"] = {{"in", 2}, {"out", 2}};
    manifest["parameters"] = nlohmann::json::array();
    manifest["parameters"].push_back(
        {{"id", "gain"}, {"label", "Gain"}, {"default", 0.25}});
    std::ofstream stream(directory / "providers" / "test-gain" / "provider.json");
    stream << manifest.dump(2) << '\n';
  }

  {
    nlohmann::json bank;
    bank["schemaVersion"] = "1.0.0";
    bank["bankId"] = "preview_fx_test";
    bank["name"] = "Preview FX test";
    bank["events"] = nlohmann::json::array();
    bank["events"].push_back({
        {"id", "evt_fx"},
        {"name", "FX"},
        {"type", "action"},
        {"layers",
         nlohmann::json::array(
             {{{"id", "lyr_audio"},
               {"name", "Audio"},
               {"audio", "audio/pitches.wav"},
               {"startTime", 0}}})},
        {"extensions",
         {{"sprout",
           {{"fx", nlohmann::json::array(
                       {{{"id", "fx_test"},
                         {"provider", "test.gain"},
                         {"params", {{"gain", 0.25}}}}})}}}}},
        {"parameters",
         nlohmann::json::array(
             {{{"id", "par_gain"},
               {"name", "testGain"},
               {"label", "Test Gain"},
               {"defaultValue", 0.25},
               {"min", 0},
               {"max", 1},
               {"target",
                {{"scope", "fx"},
                 {"groupId", "master"},
                 {"fxId", "fx_test"},
                 {"providerParam", "gain"}}}}})},
    });

    std::ofstream stream(directory / "bank" / "bank.json");
    stream << bank.dump(2) << '\n';
  }

  sprout::preview::ProviderRegistry registry({directory / "providers"}, true);
  sprout::preview::PreviewEngine engine;
  engine.setProviderRegistry(&registry);
  engine.prepare(48000, 256);

  std::string error;
  CHECK(engine.loadBundle((directory / "bank").string(), error));
  CHECK(error.empty());

  const auto status = engine.statusJson();
  CHECK(status.value("loaded", false));
  CHECK(status["parameters"].size() == 1);
  if (status["parameters"].size() == 1) {
    const auto& parameter = status["parameters"][0];
    CHECK(parameter.value("name", "") == "testGain");
    CHECK(parameter.value("supported", false));
    CHECK(parameter.value("target", "").find("Test Gain") != std::string::npos);
  }
  CHECK(status["fxErrors"].empty());

  float left[256] = {};
  float right[256] = {};
  float* outputs[2] = {left, right};

  engine.start();
  engine.render(outputs, 256);
  const float quietPeak = std::max(peak(left, 256), peak(right, 256));
  CHECK(quietPeak > 0.0001f);

  CHECK(engine.setParameter("testGain", 1.0f));
  engine.render(outputs, 256);
  const float loudPeak = std::max(peak(left, 256), peak(right, 256));
  CHECK(loudPeak > quietPeak * 2.0f);

  const auto changed = engine.statusJson();
  CHECK(std::fabs(changed["parameters"][0].value("value", 0.0) - 1.0) < 0.001);

  // Core event-scope parameters must be live too.
  {
    fs::create_directories(directory / "bank_pan");
    fs::copy_file(fs::path(SPROUT_FIXTURE_DIR) / "audio" / "pitches.wav",
                  directory / "bank_pan" / "pitches.wav",
                  fs::copy_options::overwrite_existing);
    nlohmann::json panBank;
    panBank["schemaVersion"] = "1.0.0";
    panBank["bankId"] = "preview_pan_test";
    panBank["name"] = "Preview pan test";
    panBank["events"] = nlohmann::json::array();
    panBank["events"].push_back({
        {"id", "evt_pan"},
        {"name", "Pan"},
        {"type", "action"},
        {"layers",
         nlohmann::json::array(
             {{{"id", "lyr_pan"},
               {"name", "Audio"},
               {"audio", "pitches.wav"},
               {"startTime", 0}}})},
        {"parameters",
         nlohmann::json::array(
             {{{"id", "par_pan"},
               {"name", "eventPan"},
               {"label", "Pan"},
               {"defaultValue", 0},
               {"min", -1},
               {"max", 1},
               {"target", {{"scope", "event"}, {"property", "pan"}}}}})},
    });
    std::ofstream stream(directory / "bank_pan" / "bank.json");
    stream << panBank.dump(2) << '\n';
  }

  {
    sprout::preview::PreviewEngine panEngine;
    panEngine.prepare(48000, 256);
    std::string panError;
    CHECK(panEngine.loadBundle((directory / "bank_pan").string(), panError));
    CHECK(panError.empty());
    const auto panStatus = panEngine.statusJson();
    CHECK(panStatus["parameters"].size() == 1);
    CHECK(panStatus["parameters"][0].value("supported", false));

    float panLeft[256] = {};
    float panRight[256] = {};
    float* panOutput[2] = {panLeft, panRight};
    panEngine.start();
    panEngine.render(panOutput, 256);
    CHECK(panEngine.setParameter("eventPan", -1.0f));
    panEngine.render(panOutput, 256);
    CHECK(peak(panLeft, 256) > 0.001f);
    CHECK(peak(panRight, 256) < 0.001f);
  }

  engine.stop();
  fs::remove_all(directory, code);

  if (failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("preview FX tests passed\n");
  return 0;
}

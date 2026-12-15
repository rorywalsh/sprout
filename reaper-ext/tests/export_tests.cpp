#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "export/gate.h"
#include "export/manifest.h"
#include "export/plan.h"
#include "export/report.h"
#include "export/staging.h"
#include "export/wav.h"
#include "model/model.h"

namespace {

namespace layout = sprout::layout;

int g_failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
      g_failures += 1;                                                          \
    }                                                                           \
  } while (0)

std::filesystem::path testDirectory() {
  return std::filesystem::temp_directory_path() / "sprout-export-tests";
}

void testWavRoundTrip() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  const std::string path = (directory / "stereo.wav").string();
  sprout::exporting::WavWriter writer;
  std::string error;

  CHECK(writer.open(path, 2, 48000, error));
  std::vector<double> frames(480 * 2);
  for (std::size_t index = 0; index < frames.size(); index += 1) {
    frames[index] = index % 2 == 0 ? 0.25 : -0.25;
  }
  CHECK(writer.writeFrames(frames.data(), 480, error));
  CHECK(writer.close(error));

  sprout::exporting::WavInfo info;
  CHECK(sprout::exporting::verifyWav(path, 2, 48000, info, error));
  CHECK(info.channels == 2);
  CHECK(info.sampleRate == 48000);
  CHECK(info.bitsPerSample == 24);
  CHECK(info.frames == 480);
  CHECK(std::filesystem::file_size(path) == 44 + 480 * 2 * 3);

  CHECK(!sprout::exporting::verifyWav(path, 1, 48000, info, error));
  CHECK(!sprout::exporting::verifyWav(path, 2, 44100, info, error));

  std::filesystem::remove_all(directory);
}

void testVerificationRejectsDamage() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  const std::string path = (directory / "mono.wav").string();
  sprout::exporting::WavWriter writer;
  std::string error;
  CHECK(writer.open(path, 1, 48000, error));
  const double frame = 0.5;
  CHECK(writer.writeFrames(&frame, 1, error));
  CHECK(writer.close(error));

  sprout::exporting::WavInfo info;
  CHECK(sprout::exporting::verifyWav(path, 1, 48000, info, error));

  std::ofstream stream(path, std::ios::binary | std::ios::app);
  stream.put('\0');
  stream.close();
  CHECK(!sprout::exporting::verifyWav(path, 1, 48000, info, error));

  std::filesystem::remove_all(directory);
}

void testOutputFrameCount() {
  using sprout::exporting::outputFrameCount;

  CHECK(outputFrameCount(0.8, 0.489, 0, false, 48000) ==
        static_cast<std::uint64_t>(std::llround(0.489 * 48000)));
  CHECK(outputFrameCount(0.5, 2.0, 0, false, 48000) == 24000);
  CHECK(outputFrameCount(2.0, 0.5, 0, true, 48000) == 96000);
  CHECK(outputFrameCount(2.0, 0.5, 0.1, false, 48000) ==
        static_cast<std::uint64_t>(std::llround(0.4 * 48000)));
  CHECK(outputFrameCount(0, 0.5, 0, false, 48000) == 24000);
  CHECK(outputFrameCount(1.0, 0.5, 0.6, false, 48000) == 0);
  CHECK(outputFrameCount(1.0, 0.5, 0, false, 0) == 0);
  CHECK(outputFrameCount(0.8, 23476.9 / 48000.0, 0, false, 48000) == 23476);
}

void testHashAndNames() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  const std::string first = (directory / "a.bin").string();
  const std::string second = (directory / "b.bin").string();
  const std::string third = (directory / "c.bin").string();

  {
    std::ofstream stream(first, std::ios::binary);
    stream << "same bytes";
  }
  {
    std::ofstream stream(second, std::ios::binary);
    stream << "same bytes";
  }
  {
    std::ofstream stream(third, std::ios::binary);
    stream << "different";
  }

  CHECK(!sprout::exporting::hashFile(first).empty());
  CHECK(sprout::exporting::hashFile(first) == sprout::exporting::hashFile(second));
  CHECK(sprout::exporting::hashFile(first) != sprout::exporting::hashFile(third));

  CHECK(sprout::exporting::audioFileName("intro", "pad", "soft") ==
        "audio/intro__pad__soft.wav");

  std::filesystem::remove_all(directory);
}

void testBankSelection() {
  using sprout::exporting::BankChoice;
  using sprout::exporting::selectBanks;

  const std::vector<BankChoice> banks = {
      {"core-sound", "Core Sound"},
      {"music", "Music"},
  };
  std::string error;

  const auto all = selectBanks("", banks, error);
  CHECK(error.empty());
  CHECK(all.size() == 2);

  const auto subset = selectBanks("MUSIC, core-sound", banks, error);
  CHECK(error.empty());
  CHECK(subset.size() == 2);
  CHECK(subset[0] == "music");
  CHECK(subset[1] == "core-sound");

  const auto duplicate = selectBanks("music, music", banks, error);
  CHECK(error.empty());
  CHECK(duplicate.size() == 1);

  selectBanks("missing", banks, error);
  CHECK(!error.empty());
}

void testPublishStagedBank() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);

  const std::filesystem::path staging = directory / "staging";
  const std::filesystem::path destination = directory / "destination";
  std::filesystem::create_directories(staging / "core" / "audio");
  std::filesystem::create_directories(destination / "core" / "audio");

  {
    std::ofstream stream(staging / "core" / "audio" / "a.wav", std::ios::binary);
    stream << "new audio";
  }
  {
    std::ofstream stream(staging / "core" / "staging.txt");
    stream << "Sprout staging\n";
  }
  {
    std::ofstream stream(staging / "core" / "bank.json");
    stream << "{}\n";
  }
  {
    std::ofstream stream(destination / "core" / "audio" / "old.wav", std::ios::binary);
    stream << "old audio";
  }
  {
    std::ofstream stream(destination / "core" / "unrelated.txt");
    stream << "keep me";
  }

  std::string error;
  const auto conflicts = sprout::exporting::findConflicts(destination, {"core", "music"});
  CHECK(conflicts.size() == 1);
  CHECK(conflicts[0].slug == "core");
  CHECK(sprout::exporting::findConflicts(destination, {"music"}).empty());

  CHECK(sprout::exporting::publishStagedBank(staging, destination, "core", error));
  CHECK(error.empty());
  CHECK(std::filesystem::exists(destination / "core" / "audio" / "a.wav"));
  CHECK(!std::filesystem::exists(destination / "core" / "audio" / "old.wav"));
  CHECK(std::filesystem::exists(destination / "core" / "unrelated.txt"));
  CHECK(std::filesystem::exists(destination / "core" / "staging.txt"));
  CHECK(std::filesystem::exists(destination / "core" / "bank.json"));

  CHECK(!sprout::exporting::publishStagedBank(staging, destination, "music", error));
  CHECK(!error.empty());

  std::filesystem::remove_all(directory);
}

void testManifest() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank bank;
  bank.id = "bank_core";
  bank.parameters["reverbSend"] = 0.35;
  bank.name = "Core";
  bank.slug = "core";

  layout::LayoutEvent action;
  action.id = "evt_step";
  action.slug = "footstep";
  action.name = "Footstep";
  action.type = "action";

  layout::LayoutLayer steps;
  steps.id = "lyr_footsteps";
  steps.slug = "footsteps";
  steps.name = "Footsteps";
  steps.mode = "playlist";
  steps.gainDb = -1;
  steps.playlistMode = "shuffle";
  steps.avoidImmediateRepeat = false;
  action.cooldownSec = 2;
  for (int index = 0; index < 2; index += 1) {
    layout::LayoutVariation variation;
    variation.id = "var_" + std::to_string(index);
    variation.slug = index == 0 ? "one" : "two";
    variation.name = variation.slug;
    variation.audio = "source.ogg";
    variation.lane = index;
    variation.length = 0.8;
    variation.gainDb = index == 0 ? 0 : -6;
    variation.weight = index == 0 ? 2 : 0.5;
    steps.variations.push_back(variation);
  }
  action.layers.push_back(steps);
  bank.events.push_back(action);

  layout::LayoutEvent timeline;
  timeline.id = "evt_music";
  timeline.slug = "music";
  timeline.name = "Music";
  timeline.type = "timeline";
  timeline.startSegmentId = "seg_intro";
  timeline.defaultCrossfadeSec = 0.2;
  timeline.edgeFadeSec = 0.01;
  timeline.segments.push_back({"seg_intro", "Intro", "region", 0, 8, true});

  layout::LayoutLayer bed;
  bed.id = "lyr_bed";
  bed.slug = "bed";
  bed.name = "Bed";
  bed.mode = "audio";
  layout::LayoutVariation bedVariation;
  bedVariation.id = "var_bed";
  bedVariation.slug = "bed";
  bedVariation.name = "bed";
  bedVariation.audio = "bed.ogg";
  bedVariation.length = 8;
  bed.variations.push_back(bedVariation);
  timeline.layers.push_back(bed);
  bank.events.push_back(timeline);

  std::map<std::string, std::string> audio;
  audio["footstep__footsteps__one"] = "audio/footstep__footsteps__one.wav";
  audio["footstep__footsteps__two"] = "audio/footstep__footsteps__two.wav";
  audio["music__bed__bed"] = "audio/music__bed__bed.wav";

  std::string error;
  CHECK(sprout::exporting::writeBankManifest(bank, directory, audio, error));
  CHECK(error.empty());

  std::ifstream manifestStream(directory / "bank.json");
  const std::string manifestText((std::istreambuf_iterator<char>(manifestStream)),
                                 std::istreambuf_iterator<char>());
  manifestStream.close();
  CHECK(manifestText.find("\"defaultCrossfadeSec\": 0.2") != std::string::npos);
  CHECK(manifestText.find("\"edgeFadeSec\": 0.01") != std::string::npos);

  sprout::model::Bank parsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((directory / "bank.json").string(), parsed, parseError));
  CHECK(parseError.empty());
  CHECK(parsed.bankId == "bank_core");
  CHECK(parsed.parameters.size() == 1);
  CHECK(parsed.parameters[0].id == "par_reverbSend");
  CHECK(parsed.parameters[0].name == "reverbSend");
  CHECK(parsed.parameters[0].defaultValue == 0.35);
  CHECK(parsed.parameters[0].target.has_value());
  CHECK(parsed.parameters[0].target->scope == sprout::model::TargetScope::Bank);
  CHECK(parsed.parameters[0].target->property == "reverbSend");
  CHECK(parsed.events.size() == 2);
  CHECK(parsed.events[0].layers.size() == 1);
  CHECK(parsed.events[0].layers[0].playlist.has_value());
  CHECK(parsed.events[0].layers[0].playlist->mode ==
        sprout::model::PlaylistMode::Shuffle);
  CHECK(parsed.events[0].cooldownSec == 2);
  CHECK(!parsed.events[0].layers[0].playlist->avoidImmediateRepeat);
  CHECK(parsed.events[0].layers[0].playlist->items.size() == 2);
  CHECK(parsed.events[0].layers[0].playlist->items[0].weight == 2);
  // Item volume is baked into the rendered variation, not carried in the bank.
  CHECK(parsed.events[0].layers[0].playlist->items[1].gainDb == 0);
  CHECK(parsed.events[1].segments.size() == 1);
  CHECK(parsed.events[1].segments[0].loop);
  CHECK(parsed.events[1].duration == 8);

  const std::filesystem::path musicDirectory = directory / "music";
  std::filesystem::create_directories(musicDirectory);
  layout::LayoutBank music = bank;
  music.id = "bank_music";
  music.name = "Music";
  music.slug = "music";
  music.parameters["reverbSend"] = 0.1;
  CHECK(sprout::exporting::writeBankManifest(music, musicDirectory, audio, error));
  CHECK(error.empty());

  sprout::model::Bank musicParsed;
  CHECK(sprout::model::loadBankFile((musicDirectory / "bank.json").string(), musicParsed,
                                    parseError));
  CHECK(parseError.empty());
  CHECK(musicParsed.parameters.size() == 1);
  CHECK(musicParsed.parameters[0].defaultValue == 0.1);

  std::filesystem::remove_all(directory);
}

void testPublishStagedSet() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);

  const std::filesystem::path staging = directory / "staging";
  const std::filesystem::path destination = directory / "destination";
  std::filesystem::create_directories(staging / "core" / "audio");
  std::filesystem::create_directories(staging / "music" / "audio");
  std::filesystem::create_directories(destination / "core" / "audio");
  std::filesystem::create_directories(destination / "music" / "audio");

  const auto write = [](const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary);
    stream << text;
  };

  write(staging / "core" / "audio" / "new-core.wav", "new core");
  write(staging / "core" / "bank.json", "{\"bankId\":\"core\"}");
  write(staging / "music" / "audio" / "new-music.wav", "new music");
  write(staging / "music" / "bank.json", "{\"bankId\":\"music\"}");
  write(destination / "core" / "audio" / "old-core.wav", "old core");
  write(destination / "music" / "audio" / "old-music.wav", "old music");
  write(destination / "music" / "unrelated.txt", "keep me");

  std::string error;
  CHECK(sprout::exporting::publishStagedSet(staging, destination, {"core", "music"},
                                            error));
  CHECK(error.empty());
  CHECK(std::filesystem::exists(destination / "core" / "audio" / "new-core.wav"));
  CHECK(!std::filesystem::exists(destination / "core" / "audio" / "old-core.wav"));
  CHECK(std::filesystem::exists(destination / "music" / "audio" / "new-music.wav"));
  CHECK(std::filesystem::exists(destination / "music" / "unrelated.txt"));
  CHECK(std::filesystem::exists(destination / "core" / "bank.json"));

  bool hasBackup = false;
  for (const auto& entry : std::filesystem::directory_iterator(destination)) {
    if (entry.path().filename().string().rfind(".sprout-backup-", 0) == 0) {
      hasBackup = true;
    }
  }
  CHECK(!hasBackup);

  // A missing staged bank must leave both destinations untouched.
  std::filesystem::remove_all(staging / "core" / "audio");
  write(destination / "core" / "audio" / "sentinel-core.wav", "sentinel core");
  write(destination / "music" / "audio" / "sentinel-music.wav", "sentinel music");

  CHECK(!sprout::exporting::publishStagedSet(staging, destination, {"core", "music"},
                                             error));
  CHECK(!error.empty());
  CHECK(std::filesystem::exists(destination / "core" / "audio" / "sentinel-core.wav"));
  CHECK(std::filesystem::exists(destination / "music" / "audio" / "sentinel-music.wav"));

  std::filesystem::remove_all(directory);
}

void testExportReport() {
  const std::filesystem::path directory = testDirectory();
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  sprout::exporting::BankReport core;
  core.slug = "core";
  core.name = "Core Sound";
  core.events = 1;
  core.actionEvents = 1;
  core.layers = 1;
  core.variations = 3;
  core.voiceBudget = 8;
  core.fxBaked = 1;
  core.dedupedFiles = 1;
  core.bytes = 1000;
  core.dedupedBytes = 200;
  core.warning = "short variation";

  sprout::exporting::BankReport music;
  music.slug = "music";
  music.name = "Music";
  music.events = 1;
  music.timelineEvents = 1;
  music.layers = 2;
  music.variations = 2;
  music.segments = 2;
  music.voiceBudget = 8;
  music.bytes = 2000;

  sprout::exporting::CrossBankDuplication duplication;
  sprout::exporting::SharedAudio shared;
  shared.name = "audio/music__bed__bed.wav";
  shared.slugs = {"core", "music"};
  shared.bytes = 200;
  duplication.shared.push_back(shared);
  duplication.duplicateCopies = 1;
  duplication.duplicateBytes = 200;

  std::string reportPath;
  std::string error;
  CHECK(sprout::exporting::writeExportReport(
      directory, {core, music}, {"layout warning"}, "0.1.0-test", duplication,
      reportPath, error));
  CHECK(error.empty());
  CHECK(std::filesystem::exists(reportPath));

  std::ifstream stream(reportPath);
  const std::string content((std::istreambuf_iterator<char>(stream)),
                            std::istreambuf_iterator<char>());
  CHECK(content.find("Tool: 0.1.0-test") != std::string::npos);
  CHECK(content.find("Banks: 2") != std::string::npos);
  CHECK(content.find("Bank \"core\" - Core Sound") != std::string::npos);
  CHECK(content.find("variations: 3") != std::string::npos);
  CHECK(content.find("duplicate savings") != std::string::npos);
  CHECK(content.find("voice budget") != std::string::npos);
  CHECK(content.find("short variation") != std::string::npos);
  CHECK(content.find("layout warning") != std::string::npos);
  CHECK(content.find("cross-bank duplication") != std::string::npos);
  CHECK(content.find("audio/music__bed__bed.wav") != std::string::npos);
  CHECK(content.find("core, music") != std::string::npos);

  stream.close();
  std::error_code cleanupError;
  std::filesystem::remove_all(directory, cleanupError);
}

// ---------------------------------------------------------------------------
// Reproducibility (AC-6, EXP-8)
//
// A bundle exported twice from unchanged project state must be byte-identical,
// audio included. The REAPER render path (renderVariation) reads samples from a
// PCM source and is only deterministic within one REAPER version (plan R5), so
// that step cannot run headlessly here. Everything downstream of it is
// portable: WavWriter, writeBankManifest, writeStagingReport and
// publishStagedSet are the exact functions the exporter calls, so this test
// covers every byte the exporter controls once the PCM decode is pinned.
// ---------------------------------------------------------------------------

/** Fixed source tree: one action event (playlist) and one timeline event. */
layout::LayoutBank buildReproducibleBank() {
  layout::LayoutBank bank;
  bank.id = "bank_repro";
  bank.slug = "repro";
  bank.name = "Repro";
  bank.parameters["reverbSend"] = 0.35;

  layout::LayoutEvent action;
  action.id = "evt_step";
  action.slug = "footstep";
  action.name = "Footstep";
  action.type = "action";

  layout::LayoutLayer steps;
  steps.id = "lyr_footsteps";
  steps.slug = "footsteps";
  steps.name = "Footsteps";
  steps.mode = "playlist";
  steps.playlistMode = "shuffle";
  steps.avoidImmediateRepeat = false;
  action.cooldownSec = 2;
  for (int index = 0; index < 2; index += 1) {
    layout::LayoutVariation variation;
    variation.id = "var_" + std::to_string(index);
    variation.slug = index == 0 ? "one" : "two";
    variation.name = variation.slug;
    variation.audio = index == 0 ? "source-one.wav" : "source-two.wav";
    variation.lane = index;
    variation.length = 0.5;
    variation.gainDb = index == 0 ? 0 : -6;
    variation.weight = index == 0 ? 2 : 0.5;
    steps.variations.push_back(variation);
  }
  action.layers.push_back(steps);

  layout::LayoutEvent timeline;
  timeline.id = "evt_music";
  timeline.slug = "music";
  timeline.name = "Music";
  timeline.type = "timeline";
  timeline.startSegmentId = "seg_intro";
  timeline.segments.push_back({"seg_intro", "Intro", "region", 0, 8, true});

  layout::LayoutLayer bed;
  bed.id = "lyr_bed";
  bed.slug = "bed";
  bed.name = "Bed";
  bed.mode = "audio";
  layout::LayoutVariation bedVariation;
  bedVariation.id = "var_bed";
  bedVariation.slug = "bed";
  bedVariation.name = "bed";
  bedVariation.audio = "bed.wav";
  bedVariation.length = 8;
  bed.variations.push_back(bedVariation);
  timeline.layers.push_back(bed);

  bank.events.push_back(action);
  bank.events.push_back(timeline);
  return bank;
}

/** Write a deterministic 24-bit WAV: a fixed-frequency sine, inverted for the
 *  second channel so stereo output differs from mono. */
bool writeDeterministicWav(const std::filesystem::path& path, int channels,
                           std::size_t frames, double frequency, std::string& error) {
  sprout::exporting::WavWriter writer;
  if (!writer.open(path.string(), channels, 48000, error)) return false;

  std::vector<double> buffer(frames * static_cast<std::size_t>(channels));
  for (std::size_t frame = 0; frame < frames; frame += 1) {
    const double sample =
        0.5 * std::sin(2.0 * 3.14159265358979323846 * frequency *
                       static_cast<double>(frame) / 48000.0);
    for (int channel = 0; channel < channels; channel += 1) {
      buffer[frame * static_cast<std::size_t>(channels) +
             static_cast<std::size_t>(channel)] =
          channel == 0 ? sample : -sample;
    }
  }

  if (!writer.writeFrames(buffer.data(), frames, error)) return false;
  return writer.close(error);
}

/**
 * Produce a complete bundle (audio/, staging.txt, bank.json) for `bank`, the
 * way the exporter does, but from deterministic audio instead of a PCM source.
 */
bool stageReproducibleBundle(const layout::LayoutBank& bank,
                             const std::filesystem::path& stagingRoot,
                             std::string& error) {
  error.clear();
  const std::filesystem::path bankDirectory = stagingRoot / bank.slug;
  std::error_code code;
  std::filesystem::remove_all(bankDirectory, code);
  std::filesystem::create_directories(bankDirectory / "audio", code);
  if (code) {
    error = "could not create " + bankDirectory.string() + ": " + code.message();
    return false;
  }

  std::map<std::string, std::string> variationAudio;
  int variationIndex = 0;

  const auto stageLayer = [&](const layout::LayoutEvent& event,
                              const layout::LayoutLayer& layer) -> bool {
    for (const auto& variation : layer.variations) {
      const std::string relative =
          sprout::exporting::audioFileName(event.slug, layer.slug, variation.slug);
      const std::string key =
          sprout::exporting::variationKey(event.slug, layer.slug, variation.slug);
      // Deterministic content that still differs between variations.
      const double frequency = 220.0 * (1 + (variationIndex % 5));
      const int channels = variationIndex % 2 == 0 ? 1 : 2;
      const std::filesystem::path output = bankDirectory / relative;
      if (!writeDeterministicWav(output, channels, 24000, frequency, error)) {
        return false;
      }
      variationAudio[key] = relative;
      variationIndex += 1;
    }
    return true;
  };

  for (const auto& event : bank.events) {
    for (const auto& layer : event.layers) {
      if (!stageLayer(event, layer)) return false;
    }
    for (const auto& group : event.groups) {
      for (const auto& layer : group.layers) {
        if (!stageLayer(event, layer)) return false;
      }
    }
  }

  sprout::exporting::writeStagingReport(bankDirectory, bank, variationAudio);
  return sprout::exporting::writeBankManifest(bank, bankDirectory, variationAudio,
                                              error);
}

/** Every regular file under `root`, as paths relative to `root`, sorted. */
std::vector<std::filesystem::path> listRelativeFiles(const std::filesystem::path& root) {
  std::vector<std::filesystem::path> files;
  std::error_code code;
  for (std::filesystem::recursive_directory_iterator it(root, code), end; it != end;
       it.increment(code)) {
    if (code) break;
    if (it->is_regular_file(code)) {
      files.push_back(std::filesystem::relative(it->path(), root));
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

bool byteIdentical(const std::filesystem::path& first,
                   const std::filesystem::path& second, std::string& mismatch) {
  std::error_code code;
  const auto firstSize = std::filesystem::file_size(first, code);
  const auto secondSize = std::filesystem::file_size(second, code);
  if (code) {
    mismatch = code.message();
    return false;
  }
  if (firstSize != secondSize) {
    mismatch = first.string() + " (" + std::to_string(firstSize) + " bytes) vs " +
               second.string() + " (" + std::to_string(secondSize) + " bytes)";
    return false;
  }

  std::ifstream firstStream(first, std::ios::binary);
  std::ifstream secondStream(second, std::ios::binary);
  std::vector<char> firstBytes(static_cast<std::size_t>(firstSize));
  std::vector<char> secondBytes(static_cast<std::size_t>(secondSize));
  firstStream.read(firstBytes.data(),
                   static_cast<std::streamsize>(firstBytes.size()));
  secondStream.read(secondBytes.data(),
                    static_cast<std::streamsize>(secondBytes.size()));
  if (firstBytes != secondBytes) {
    mismatch = first.string() + " and " + second.string() + " differ in content";
    return false;
  }
  return true;
}

void testExportReproducibility() {
  const std::filesystem::path directory = testDirectory() / "repro";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  const layout::LayoutBank bank = buildReproducibleBank();
  const std::filesystem::path firstStaging = directory / "staging-a";
  const std::filesystem::path secondStaging = directory / "staging-b";
  const std::filesystem::path firstDestination = directory / "export-a";
  const std::filesystem::path secondDestination = directory / "export-b";

  std::string error;
  CHECK(stageReproducibleBundle(bank, firstStaging, error));
  CHECK(error.empty());
  CHECK(stageReproducibleBundle(bank, secondStaging, error));
  CHECK(error.empty());

  CHECK(sprout::exporting::publishStagedSet(firstStaging, firstDestination, {"repro"},
                                            error));
  CHECK(error.empty());
  CHECK(sprout::exporting::publishStagedSet(secondStaging, secondDestination,
                                            {"repro"}, error));
  CHECK(error.empty());

  const std::filesystem::path firstBundle = firstDestination / "repro";
  const std::filesystem::path secondBundle = secondDestination / "repro";

  const auto firstFiles = listRelativeFiles(firstBundle);
  const auto secondFiles = listRelativeFiles(secondBundle);
  CHECK(firstFiles == secondFiles);
  CHECK(firstFiles.size() >= 3);  // bank.json, staging.txt and at least one audio file

  bool hasAudio = false;
  for (const auto& relative : firstFiles) {
    if (relative.parent_path() == "audio") hasAudio = true;
    std::string mismatch;
    CHECK(byteIdentical(firstBundle / relative, secondBundle / relative, mismatch));
    if (!mismatch.empty()) std::fprintf(stderr, "  %s\n", mismatch.c_str());
  }
  CHECK(hasAudio);

  // Negative control: a changed bank parameter must change the manifest bytes.
  layout::LayoutBank changed = bank;
  changed.parameters["reverbSend"] = 0.5;
  const std::filesystem::path changedStaging = directory / "staging-c";
  std::string changedError;
  CHECK(stageReproducibleBundle(changed, changedStaging, changedError));
  CHECK(changedError.empty());
  std::string mismatch;
  CHECK(!byteIdentical(firstBundle / "bank.json", changedStaging / "repro" / "bank.json",
                       mismatch));

  std::filesystem::remove_all(directory);
}

void testGroupAndScatterManifest() {
  const std::filesystem::path directory = testDirectory() / "groups";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank bank;
  bank.id = "bank_groups";
  bank.slug = "groups";
  bank.name = "Groups";

  layout::LayoutEvent action;
  action.id = "evt_distant";
  action.slug = "distant";
  action.name = "Distant";
  action.type = "action";

  layout::LayoutLayer direct;
  direct.id = "lyr_direct";
  direct.slug = "direct";
  direct.name = "Direct";
  direct.mode = "audio";
  direct.variations.push_back({"var_direct", "direct", "direct", "direct.wav", 0, 0, 1.0});
  action.layers.push_back(direct);

  layout::LayoutGroup group;
  group.id = "grp_far";
  group.name = "Far";
  layout::LayoutLayer scatter;
  scatter.id = "lyr_scatter";
  scatter.slug = "scatter";
  scatter.name = "Scatter";
  scatter.mode = "scatter";
  scatter.scatterRate = 6;
  scatter.scatterMaxConcurrent = 4;
  scatter.scatterPanSpread = 0.25;
  scatter.variations = {
      {"var_s1", "s1", "s1", "s1.wav", 0, 0, 1.0},
      {"var_s2", "s2", "s2", "s2.wav", 0, 3.0, 1.0},
  };
  group.layers.push_back(scatter);
  action.groups.push_back(group);
  bank.events.push_back(action);

  std::map<std::string, std::string> audio;
  audio["distant__direct__direct"] = "audio/distant__direct__direct.wav";
  audio["distant__scatter__s1"] = "audio/distant__scatter__s1.wav";
  audio["distant__scatter__s2"] = "audio/distant__scatter__s2.wav";

  std::string error;
  CHECK(sprout::exporting::writeBankManifest(bank, directory, audio, error));
  CHECK(error.empty());

  sprout::model::Bank parsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((directory / "bank.json").string(), parsed, parseError));
  CHECK(parseError.empty());
  CHECK(parsed.events.size() == 1);

  const auto& event = parsed.events[0];
  CHECK(event.groups.size() == 1);
  CHECK(event.groups[0].id == "grp_far");
  CHECK(event.groups[0].name == "Far");
  CHECK(event.layers.size() == 2);  // direct layer + grouped scatter layer

  const sprout::model::Layer* scatterLayer = nullptr;
  for (const auto& layer : event.layers) {
    if (layer.id == "lyr_scatter") scatterLayer = &layer;
  }
  CHECK(scatterLayer != nullptr);
  if (scatterLayer != nullptr) {
    CHECK(scatterLayer->groupId == "grp_far");
    CHECK(scatterLayer->scatter.has_value());
    CHECK(scatterLayer->scatter->items.size() == 2);
    CHECK(scatterLayer->scatter->spawnRate == 6);
    CHECK(scatterLayer->scatter->maxConcurrent == 4);
    CHECK(scatterLayer->duration.has_value());
    // Action content span: max(position + length) over the pool = 3.0 + 1.0.
    CHECK(*scatterLayer->duration == 4.0);
  }

  {
    std::ifstream stream(directory / "bank.json");
    const std::string content((std::istreambuf_iterator<char>(stream)),
                              std::istreambuf_iterator<char>());
    CHECK(content.find("\"groups\"") != std::string::npos);
    CHECK(content.find("\"groupId\": \"grp_far\"") != std::string::npos);
    CHECK(content.find("\"scatter\"") != std::string::npos);
    CHECK(content.find("\"duration\"") != std::string::npos);
    CHECK(content.find("\"spawnRate\"") != std::string::npos);
  }

  std::filesystem::remove_all(directory);
}

void testMultiBankExport() {
  // AC-50 / AC-53: two banks export as two self-contained bundles, each with its
  // own bank.json, distinct bankId and its own bank parameters.
  const std::filesystem::path directory = testDirectory() / "multibank";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank core = buildReproducibleBank();
  core.id = "bank_core";
  core.slug = "core";
  core.name = "Core";

  layout::LayoutBank music = core;
  music.id = "bank_music";
  music.slug = "music";
  music.name = "Music";
  music.parameters["reverbSend"] = 0.1;

  const std::filesystem::path staging = directory / "staging";
  const std::filesystem::path destination = directory / "destination";

  std::string error;
  CHECK(stageReproducibleBundle(core, staging, error));
  CHECK(error.empty());
  CHECK(stageReproducibleBundle(music, staging, error));
  CHECK(error.empty());

  CHECK(sprout::exporting::publishStagedSet(staging, destination, {"core", "music"},
                                            error));
  CHECK(error.empty());

  CHECK(std::filesystem::exists(destination / "core" / "bank.json"));
  CHECK(std::filesystem::exists(destination / "music" / "bank.json"));
  CHECK(std::filesystem::exists(destination / "core" / "audio"));
  CHECK(std::filesystem::exists(destination / "music" / "audio"));

  sprout::model::Bank coreParsed;
  sprout::model::Bank musicParsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((destination / "core" / "bank.json").string(),
                                    coreParsed, parseError));
  CHECK(parseError.empty());
  CHECK(sprout::model::loadBankFile((destination / "music" / "bank.json").string(),
                                    musicParsed, parseError));
  CHECK(parseError.empty());

  CHECK(coreParsed.bankId == "bank_core");
  CHECK(musicParsed.bankId == "bank_music");
  CHECK(coreParsed.parameters.size() == 1);
  CHECK(coreParsed.parameters[0].defaultValue == 0.35);
  CHECK(musicParsed.parameters.size() == 1);
  CHECK(musicParsed.parameters[0].defaultValue == 0.1);

  std::filesystem::remove_all(directory);
}

void testBankFxManifest() {
  // AC-56: event and group folder FX are declarative bank FX in the manifest,
  // while the bounce stays dry (baking is covered in export_reaper.cpp).
  const std::filesystem::path directory = testDirectory() / "bankfx";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank bank;
  bank.id = "bank_fx";
  bank.slug = "fx";
  bank.name = "FX";

  layout::LayoutEvent action;
  action.id = "evt_fx";
  action.slug = "fx";
  action.name = "FX";
  action.type = "action";

  layout::LayoutFx masterFx;
  masterFx.id = "fx_master";
  masterFx.type = "gain";
  masterFx.params["gainDb"] = -3;
  action.fx.push_back(masterFx);

  layout::LayoutLayer direct;
  direct.id = "lyr_direct";
  direct.slug = "direct";
  direct.name = "Direct";
  direct.mode = "audio";
  direct.variations.push_back({"var_direct", "direct", "direct", "direct.wav", 0, 0, 1.0});
  action.layers.push_back(direct);

  layout::LayoutGroup group;
  group.id = "grp_far";
  group.name = "Far";
  layout::LayoutFx lowpass;
  lowpass.id = "fx_lp";
  lowpass.type = "lowpass";
  lowpass.params["cutoffHz"] = 800;
  lowpass.params["q"] = 0.707;
  group.fx.push_back(lowpass);
  action.groups.push_back(group);
  bank.events.push_back(action);

  std::map<std::string, std::string> audio;
  audio["fx__direct__direct"] = "audio/fx__direct__direct.wav";

  std::string error;
  std::vector<std::string> warnings;
  sprout::exporting::ManifestOptions options;
  options.warnings = &warnings;
  CHECK(sprout::exporting::writeBankManifest(bank, directory, audio, error,
                                             options));
  CHECK(error.empty());
  CHECK(warnings.size() == 2);
  bool warnedMaster = false;
  bool warnedLowpass = false;
  for (const std::string& warning : warnings) {
    CHECK(warning.find("has no runtime parameter") != std::string::npos);
    if (warning.find("fx_master") != std::string::npos) warnedMaster = true;
    if (warning.find("fx_lp") != std::string::npos) warnedLowpass = true;
  }
  CHECK(warnedMaster);
  CHECK(warnedLowpass);

  sprout::model::Bank parsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((directory / "bank.json").string(), parsed, parseError));
  CHECK(parseError.empty());
  CHECK(parsed.events.size() == 1);
  CHECK(parsed.events[0].fx.size() == 1);
  CHECK(parsed.events[0].fx[0].id == "fx_master");
  CHECK(parsed.events[0].fx[0].type == "gain");
  CHECK(parsed.events[0].groups.size() == 1);
  CHECK(parsed.events[0].groups[0].fx.size() == 1);
  CHECK(parsed.events[0].groups[0].fx[0].id == "fx_lp");
  CHECK(parsed.events[0].groups[0].fx[0].type == "lowpass");

  {
    std::ifstream stream(directory / "bank.json");
    const std::string content((std::istreambuf_iterator<char>(stream)),
                              std::istreambuf_iterator<char>());
    CHECK(content.find("\"fx\"") != std::string::npos);
    CHECK(content.find("\"lowpass\"") != std::string::npos);
    CHECK(content.find("\"cutoffHz\"") != std::string::npos);
  }

  std::filesystem::remove_all(directory);
}

void testExtensionFxManifest() {
  // T084d: custom extension FX serialise a provider id and public params only,
  // grouped under extensions.<vendor>.fx, never raw plugin state.
  const std::filesystem::path directory = testDirectory() / "extfx";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank bank;
  bank.id = "bank_ext";
  bank.slug = "ext";
  bank.name = "Ext";

  layout::LayoutEvent action;
  action.id = "evt_ext";
  action.slug = "ext";
  action.name = "Ext";
  action.type = "action";

  layout::LayoutLayer direct;
  direct.id = "lyr_direct";
  direct.slug = "direct";
  direct.name = "Direct";
  direct.mode = "audio";
  direct.variations.push_back({"var_direct", "direct", "direct", "direct.wav", 0, 0, 1.0});
  action.layers.push_back(direct);

  layout::LayoutExtFx eventFx;
  eventFx.id = "fx_evt";
  eventFx.vendor = "csound";
  eventFx.provider = "csound.grain";
  eventFx.params["density"] = 12;
  eventFx.bypass = true;
  action.extFx.push_back(eventFx);

  layout::LayoutGroup group;
  group.id = "grp_far";
  group.name = "Far";
  layout::LayoutExtFx groupFx;
  groupFx.id = "fx_custom";
  groupFx.vendor = "cabbage";
  groupFx.provider = "cabbage.sprout-lowpass";
  groupFx.params["cutoff"] = 800;
  groupFx.params["resonance"] = 0.5;
  group.extFx.push_back(groupFx);
  action.groups.push_back(group);

  bank.events.push_back(action);

  std::map<std::string, std::string> audio;
  audio["ext__direct__direct"] = "audio/ext__direct__direct.wav";

  std::string error;
  CHECK(sprout::exporting::writeBankManifest(bank, directory, audio, error));
  CHECK(error.empty());

  {
    std::ifstream stream(directory / "bank.json");
    const std::string content((std::istreambuf_iterator<char>(stream)),
                              std::istreambuf_iterator<char>());
    CHECK(content.find("\"extensions\"") != std::string::npos);
    CHECK(content.find("\"cabbage\"") != std::string::npos);
    CHECK(content.find("\"csound\"") != std::string::npos);
    CHECK(content.find("\"provider\": \"cabbage.sprout-lowpass\"") != std::string::npos);
    CHECK(content.find("\"cutoff\": 800") != std::string::npos);
    CHECK(content.find("\"bypass\": true") != std::string::npos);
    // Only the provider id and declared values are written.
    CHECK(content.find("VST") == std::string::npos);
    CHECK(content.find(".dll") == std::string::npos);
  }

  std::filesystem::remove_all(directory);
}

void testStagedSetGate() {
  const std::filesystem::path directory = testDirectory() / "gate";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank core = buildReproducibleBank();
  core.id = "bank_core";
  core.slug = "core";
  core.name = "Core";

  layout::LayoutBank music = core;
  music.id = "bank_music";
  music.slug = "music";
  music.name = "Music";

  const std::filesystem::path staging = directory / "staging";
  std::string error;
  CHECK(stageReproducibleBundle(core, staging, error));
  CHECK(error.empty());
  CHECK(stageReproducibleBundle(music, staging, error));
  CHECK(error.empty());

  // A valid set passes the gate.
  CHECK(sprout::exporting::validateStagedSet(staging, {"core", "music"}, error));
  CHECK(error.empty());

  // Case-insensitive duplicate slugs are rejected.
  CHECK(!sprout::exporting::validateStagedSet(staging, {"core", "Core"}, error));
  CHECK(!error.empty());

  // Duplicate bank ids across the set are rejected (EXP-26).
  layout::LayoutBank clash = music;
  clash.id = "bank_core";
  CHECK(stageReproducibleBundle(clash, staging, error));
  CHECK(error.empty());
  CHECK(!sprout::exporting::validateStagedSet(staging, {"core", "music"}, error));
  CHECK(error.find("used by more than one bank") != std::string::npos);

  // AC-52: one invalid bank blocks the whole set; the destination is untouched.
  CHECK(stageReproducibleBundle(music, staging, error));
  {
    std::ofstream out(staging / "music" / "bank.json", std::ios::trunc);
    out << "{\n  \"schemaVersion\": \"2.1.0\",\n  \"bankId\": \"bank_music\",\n"
           "  \"name\": \"Music\",\n  \"events\": []\n}\n";
  }

  const std::filesystem::path destination = directory / "destination";
  std::filesystem::create_directories(destination / "core");
  std::filesystem::create_directories(destination / "music");
  {
    std::ofstream out(destination / "core" / "sentinel.txt");
    out << "keep core";
  }
  {
    std::ofstream out(destination / "music" / "sentinel.txt");
    out << "keep music";
  }

  CHECK(!sprout::exporting::validateStagedSet(staging, {"core", "music"}, error));
  CHECK(error.find("no events") != std::string::npos);

  {
    std::ifstream in(destination / "core" / "sentinel.txt");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    CHECK(text == "keep core");
  }
  {
    std::ifstream in(destination / "music" / "sentinel.txt");
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    CHECK(text == "keep music");
  }

  std::filesystem::remove_all(directory);
}

void testCrossBankDuplication() {
  const std::filesystem::path directory = testDirectory() / "dup";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank core = buildReproducibleBank();
  core.id = "bank_core";
  core.slug = "core";
  core.name = "Core";

  layout::LayoutBank music = core;
  music.id = "bank_music";
  music.slug = "music";
  music.name = "Music";

  const std::filesystem::path staging = directory / "staging";
  std::string error;
  CHECK(stageReproducibleBundle(core, staging, error));
  CHECK(error.empty());
  CHECK(stageReproducibleBundle(music, staging, error));
  CHECK(error.empty());

  // The same deterministic audio is staged in both banks: each file is shared.
  const sprout::exporting::CrossBankDuplication duplication =
      sprout::exporting::measureCrossBankDuplication(staging, {"core", "music"});
  CHECK(duplication.shared.size() == 3);
  CHECK(duplication.duplicateCopies == 3);
  CHECK(duplication.duplicateBytes > 0);
  for (const auto& shared : duplication.shared) {
    CHECK(shared.slugs.size() == 2);
    CHECK(shared.bytes > 0);
  }

  // A subset measure reports no cross-bank duplication.
  const sprout::exporting::CrossBankDuplication single =
      sprout::exporting::measureCrossBankDuplication(staging, {"core"});
  CHECK(single.shared.empty());
  CHECK(single.duplicateBytes == 0);

  std::filesystem::remove_all(directory);
}

void testSubsetExport() {
  // AC-54: publishing a subset leaves the unselected bundle byte-identical.
  const std::filesystem::path directory = testDirectory() / "subset";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank core = buildReproducibleBank();
  core.id = "bank_core";
  core.slug = "core";
  core.name = "Core";

  layout::LayoutBank music = core;
  music.id = "bank_music";
  music.slug = "music";
  music.name = "Music";

  const std::filesystem::path staging = directory / "staging";
  const std::filesystem::path destination = directory / "destination";
  std::string error;
  CHECK(stageReproducibleBundle(core, staging, error));
  CHECK(error.empty());
  CHECK(stageReproducibleBundle(music, staging, error));
  CHECK(error.empty());
  CHECK(sprout::exporting::publishStagedSet(staging, destination, {"core", "music"},
                                            error));
  CHECK(error.empty());

  const std::filesystem::path musicBundle = destination / "music";
  const auto before = listRelativeFiles(musicBundle);
  std::map<std::string, std::string> beforeHashes;
  for (const auto& relative : before) {
    beforeHashes[relative.string()] =
        sprout::exporting::hashFile((musicBundle / relative).string());
  }

  // Re-publish only Core.
  CHECK(sprout::exporting::publishStagedSet(staging, destination, {"core"}, error));
  CHECK(error.empty());

  const auto after = listRelativeFiles(musicBundle);
  CHECK(after.size() == before.size());
  for (const auto& relative : after) {
    const auto found = beforeHashes.find(relative.string());
    CHECK(found != beforeHashes.end());
    if (found != beforeHashes.end()) {
      CHECK(found->second ==
            sprout::exporting::hashFile((musicBundle / relative).string()));
    }
  }

  // The untouched bundle still loads.
  sprout::model::Bank parsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((musicBundle / "bank.json").string(), parsed,
                                    parseError));
  CHECK(parseError.empty());

  std::filesystem::remove_all(directory);
}

void testRuntimeParametersAndRequirements() {
  const std::filesystem::path directory = testDirectory() / "requirements";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  const std::string providerHash =
      "sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

  layout::LayoutBank bank;
  bank.id = "bank_req";
  bank.slug = "req";
  bank.name = "Requirements";

  layout::LayoutParameter bankParam;
  bankParam.id = "par_bank_reverb";
  bankParam.name = "reverbSend";
  bankParam.min = 0;
  bankParam.max = 1;
  bankParam.defaultValue = 0.2;
  bankParam.hasTarget = true;
  bankParam.target.scope = "bank";
  bankParam.target.property = "reverbSend";
  bank.parameterSpecs.push_back(bankParam);
  bank.parameters["reverbSend"] = 0.9;  // legacy duplicate must be ignored

  layout::LayoutEvent event;
  event.id = "evt_req";
  event.slug = "req";
  event.name = "Req";
  event.type = "action";

  layout::LayoutLayer layer;
  layer.id = "lyr_req";
  layer.slug = "layer";
  layer.name = "Layer";
  layer.mode = "audio";
  layer.variations.push_back({"var_req", "one", "One", "one.wav", 0, 0, 1});
  event.layers.push_back(layer);

  layout::LayoutFx lowpass;
  lowpass.id = "fx_lp";
  lowpass.type = "lowpass";
  lowpass.params["cutoffHz"] = 800;
  event.fx.push_back(lowpass);

  layout::LayoutParameter cutoff;
  cutoff.id = "par_cutoff";
  cutoff.name = "cutoff";
  cutoff.min = 120;
  cutoff.max = 16000;
  cutoff.defaultValue = 800;
  cutoff.hasTarget = true;
  cutoff.target.scope = "fx";
  cutoff.target.groupId = "master";
  cutoff.target.fxId = "fx_lp";
  cutoff.target.property = "cutoffHz";
  event.parameters.push_back(cutoff);

  layout::LayoutExtFx tape;
  tape.id = "fx_tape";
  tape.vendor = "acme";
  tape.provider = "acme.tape";
  tape.params["drive"] = 0.4;
  event.extFx.push_back(tape);

  layout::LayoutParameter eventGain;
  eventGain.id = "par_event_gain";
  eventGain.name = "event_gain";
  eventGain.min = -24;
  eventGain.max = 6;
  eventGain.defaultValue = 0;
  eventGain.hasTarget = true;
  eventGain.target.scope = "event";
  eventGain.target.property = "gainDb";
  event.parameters.push_back(eventGain);

  layout::LayoutParameter tapeDrive;
  tapeDrive.id = "par_tape_drive";
  tapeDrive.name = "tape_drive";
  tapeDrive.label = "Tape Drive";
  tapeDrive.min = 0;
  tapeDrive.max = 1;
  tapeDrive.defaultValue = 0.4;
  tapeDrive.hasTarget = true;
  tapeDrive.target.scope = "fx";
  tapeDrive.target.groupId = "master";
  tapeDrive.target.fxId = "fx_tape";
  tapeDrive.target.providerParam = "drive";
  event.parameters.push_back(tapeDrive);

  layout::LayoutGroup group;
  group.id = "grp_far";
  group.name = "Far";
  layout::LayoutParameter groupGain;
  groupGain.id = "par_group_gain";
  groupGain.name = "group_gain";
  groupGain.min = -24;
  groupGain.max = 6;
  groupGain.defaultValue = 0;
  groupGain.hasTarget = true;
  groupGain.target.scope = "group";
  groupGain.target.groupId = "grp_far";
  groupGain.target.property = "gainDb";
  group.parameters.push_back(groupGain);
  event.groups.push_back(group);

  bank.events.push_back(event);

  std::map<std::string, std::string> audio;
  audio["req__layer__one"] = "audio/req__layer__one.wav";

  for (const char* name :
       {"req", "target", "missing-fx", "wrong-hash", "unresolved",
        "unresolved-target"}) {
    std::filesystem::create_directories(directory / name);
  }

  std::map<std::string, sprout::exporting::ProviderRequirement> installed;
  installed["acme.tape"] = {"1.2.0", providerHash};

  std::vector<std::string> warnings;
  sprout::exporting::ManifestOptions options;
  options.providers = &installed;
  options.warnings = &warnings;

  const std::filesystem::path bundle = directory / "req";
  std::string error;
  CHECK(sprout::exporting::writeBankManifest(bank, bundle, audio, error, options));
  CHECK(error.empty());
  CHECK(warnings.empty());

  sprout::model::Bank parsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((bundle / "bank.json").string(), parsed,
                                    parseError));
  CHECK(parseError.empty());
  CHECK(parsed.parameters.size() == 1);
  CHECK(parsed.parameters[0].name == "reverbSend");
  CHECK(parsed.parameters[0].defaultValue == 0.2);
  CHECK(parsed.events.size() == 1);
  CHECK(parsed.events[0].parameters.size() == 4);

  bool foundDrive = false;
  for (const auto& parameter : parsed.events[0].parameters) {
    if (parameter.name != "tape_drive") continue;
    foundDrive = true;
    CHECK(parameter.target.has_value());
    CHECK(parameter.target->scope == sprout::model::TargetScope::Fx);
    CHECK(parameter.target->fxId == "fx_tape");
    CHECK(parameter.target->providerParam == "drive");
  }
  CHECK(foundDrive);

  {
    std::ifstream stream(bundle / "bank.json");
    const std::string text((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());
    CHECK(text.find("\"unit\"") == std::string::npos);
    CHECK(text.find("\"providerParam\": \"drive\"") != std::string::npos);
  }

  {
    std::ifstream stream(bundle / "requirements.json");
    const std::string text((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());
    CHECK(text.find("\"standardFx\": [\"lowpass\"]") != std::string::npos);
    CHECK(text.find("\"id\": \"acme.tape\"") != std::string::npos);
    CHECK(text.find("\"version\": \"1.2.0\"") != std::string::npos);
    CHECK(text.find(providerHash) != std::string::npos);
    CHECK(text.find("\"unresolvedProviders\": []") != std::string::npos);
  }

  const auto writeCapabilities = [&](const std::string& name,
                                     const std::string& standardFx,
                                     const std::string& hash) {
    const std::filesystem::path path = directory / name;
    std::ofstream out(path, std::ios::trunc);
    out << "{\n"
        << "  \"schemaVersion\": \"2.1.0\",\n"
        << "  \"name\": \"Target\",\n"
        << "  \"kind\": \"runtime\",\n"
        << "  \"codecs\": [\"wav\", \"ogg\"],\n"
        << "  \"standardFx\": " << standardFx << ",\n"
        << "  \"providers\": [\n"
        << "    { \"id\": \"acme.tape\", \"version\": \"1.2.0\", \"hash\": \""
        << hash << "\" }\n"
        << "  ]\n"
        << "}\n";
    return path;
  };

  const std::filesystem::path matching =
      writeCapabilities("matching.json", "[\"lowpass\"]", providerHash);
  options.targetCapabilitiesPath = matching.string();
  const std::filesystem::path targetBundle = directory / "target";
  CHECK(sprout::exporting::writeBankManifest(bank, targetBundle, audio, error,
                                             options));
  CHECK(error.empty());

  const std::filesystem::path missingFx =
      writeCapabilities("missing-fx.json", "[]", providerHash);
  options.targetCapabilitiesPath = missingFx.string();
  const std::filesystem::path missingFxBundle = directory / "missing-fx";
  CHECK(!sprout::exporting::writeBankManifest(bank, missingFxBundle, audio, error,
                                              options));
  CHECK(error.find("standard FX \"lowpass\"") != std::string::npos);

  const std::filesystem::path wrongHash = writeCapabilities(
      "wrong-hash.json", "[\"lowpass\"]",
      "sha256:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
  options.targetCapabilitiesPath = wrongHash.string();
  const std::filesystem::path wrongHashBundle = directory / "wrong-hash";
  CHECK(!sprout::exporting::writeBankManifest(bank, wrongHashBundle, audio, error,
                                              options));
  CHECK(error.find("provider \"acme.tape\"") != std::string::npos);

  // Without a target, a missing provider is a warning and still exports.
  std::map<std::string, sprout::exporting::ProviderRequirement> none;
  warnings.clear();
  options.providers = &none;
  options.targetCapabilitiesPath.clear();
  options.warnings = &warnings;
  const std::filesystem::path unresolvedBundle = directory / "unresolved";
  CHECK(sprout::exporting::writeBankManifest(bank, unresolvedBundle, audio, error,
                                             options));
  CHECK(!warnings.empty());
  CHECK(warnings[0].find("acme.tape") != std::string::npos);
  {
    std::ifstream stream(unresolvedBundle / "requirements.json");
    const std::string text((std::istreambuf_iterator<char>(stream)),
                           std::istreambuf_iterator<char>());
    CHECK(text.find("\"unresolvedProviders\": [\"acme.tape\"]") !=
          std::string::npos);
  }

  // With a target selected, an unresolved provider blocks export.
  options.providers = &none;
  options.targetCapabilitiesPath = matching.string();
  CHECK(!sprout::exporting::writeBankManifest(bank, directory / "unresolved-target",
                                              audio, error, options));
  CHECK(error.find("cannot be validated") != std::string::npos);

  std::filesystem::remove_all(directory);
}

}  // namespace

void testVariationGroupsManifest() {
  const std::filesystem::path directory = testDirectory() / "variation-groups";
  std::filesystem::remove_all(directory);
  std::filesystem::create_directories(directory);

  layout::LayoutBank bank;
  bank.id = "bank_groups";
  bank.slug = "groups";
  bank.name = "Groups";

  layout::LayoutEvent event;
  event.id = "evt_steps";
  event.slug = "footsteps";
  event.name = "Footsteps";
  event.type = "action";

  layout::LayoutLayer layer;
  layer.id = "lyr_steps";
  layer.slug = "steps";
  layer.name = "Steps";
  layer.mode = "playlist";
  layer.playlistMode = "shuffle";
  layer.playlistSelector = "surface";
  layer.playlistDefaultGroup = "gravel";
  layout::LayoutVariation gravel{"var_gravel", "gravel", "gravel", "gravel.wav", 0, 0, 0.5};
  gravel.group = "gravel";
  layout::LayoutVariation concrete{"var_concrete", "concrete", "concrete", "concrete.wav", 1, 0, 0.5};
  concrete.group = "concrete";
  layer.variations = {gravel, concrete};
  event.layers.push_back(layer);
  bank.events.push_back(event);

  std::map<std::string, std::string> audio;
  audio["footsteps__steps__gravel"] = "audio/footsteps__steps__gravel.wav";
  audio["footsteps__steps__concrete"] = "audio/footsteps__steps__concrete.wav";

  std::string error;
  CHECK(sprout::exporting::writeBankManifest(bank, directory, audio, error));
  CHECK(error.empty());

  std::ifstream stream(directory / "bank.json");
  const std::string text((std::istreambuf_iterator<char>(stream)),
                         std::istreambuf_iterator<char>());
  CHECK(text.find("\"selector\": \"surface\"") != std::string::npos);
  CHECK(text.find("\"defaultGroup\": \"gravel\"") != std::string::npos);
  CHECK(text.find("\"group\": \"concrete\"") != std::string::npos);

  sprout::model::Bank parsed;
  std::string parseError;
  CHECK(sprout::model::loadBankFile((directory / "bank.json").string(), parsed,
                                    parseError));
  CHECK(parseError.empty());
  CHECK(parsed.events[0].layers[0].playlist.has_value());
  CHECK(parsed.events[0].layers[0].playlist->selector == "surface");
  CHECK(parsed.events[0].layers[0].playlist->defaultGroup == "gravel");
  CHECK(parsed.events[0].layers[0].playlist->items[1].group == "concrete");

  std::filesystem::remove_all(directory);
}

int main() {
  testWavRoundTrip();
  testVerificationRejectsDamage();
  testOutputFrameCount();
  testHashAndNames();
  testBankSelection();
  testPublishStagedBank();
  testPublishStagedSet();
  testManifest();
  testExportReport();
  testExportReproducibility();
  testGroupAndScatterManifest();
  testMultiBankExport();
  testBankFxManifest();
  testExtensionFxManifest();
  testRuntimeParametersAndRequirements();
  testStagedSetGate();
  testCrossBankDuplication();
  testSubsetExport();
  testVariationGroupsManifest();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d export check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("export tests passed\n");
  return 0;
}

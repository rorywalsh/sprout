#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "export/manifest.h"
#include "export/plan.h"
#include "export/report.h"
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
  steps.playlistCooldownSec = 2;
  steps.avoidImmediateRepeat = false;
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
    variation.cooldownSec = index == 0 ? -1 : 1.5;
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
  CHECK(parsed.events[0].layers[0].playlist->cooldownSec == 2);
  CHECK(!parsed.events[0].layers[0].playlist->avoidImmediateRepeat);
  CHECK(parsed.events[0].layers[0].playlist->items.size() == 2);
  CHECK(parsed.events[0].layers[0].playlist->items[0].weight == 2);
  CHECK(parsed.events[0].layers[0].playlist->items[1].cooldownSec.has_value());
  CHECK(*parsed.events[0].layers[0].playlist->items[1].cooldownSec == 1.5);
  CHECK(parsed.events[0].layers[0].playlist->items[1].gainDb == -6);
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

  std::string reportPath;
  std::string error;
  CHECK(sprout::exporting::writeExportReport(
      directory, {core, music}, {"layout warning"}, "0.1.0-test", reportPath, error));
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

  stream.close();
  std::error_code cleanupError;
  std::filesystem::remove_all(directory, cleanupError);
}

}  // namespace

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

  if (g_failures != 0) {
    std::fprintf(stderr, "%d export check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("export tests passed\n");
  return 0;
}

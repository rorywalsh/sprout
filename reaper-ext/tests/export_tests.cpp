#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "export/wav.h"

namespace {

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

}  // namespace

int main() {
  testWavRoundTrip();
  testVerificationRejectsDamage();
  testHashAndNames();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d export check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("export tests passed\n");
  return 0;
}

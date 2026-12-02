#include "export/wav.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <vector>

namespace sprout::exporting {
namespace {

void putU16(std::ostream& stream, std::uint16_t value) {
  const char bytes[2] = {static_cast<char>(value & 0xFF),
                         static_cast<char>((value >> 8) & 0xFF)};
  stream.write(bytes, 2);
}

void putU32(std::ostream& stream, std::uint32_t value) {
  const char bytes[4] = {static_cast<char>(value & 0xFF),
                         static_cast<char>((value >> 8) & 0xFF),
                         static_cast<char>((value >> 16) & 0xFF),
                         static_cast<char>((value >> 24) & 0xFF)};
  stream.write(bytes, 4);
}

std::uint16_t readU16(const char* bytes) {
  return static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[0])) |
         (static_cast<std::uint16_t>(static_cast<unsigned char>(bytes[1])) << 8);
}

std::uint32_t readU32(const char* bytes) {
  return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[0])) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[1])) << 8) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[2])) << 16) |
         (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[3])) << 24);
}

void patchU32(std::ofstream& stream, std::streampos position, std::uint32_t value) {
  stream.seekp(position);
  putU32(stream, value);
  stream.seekp(0, std::ios::end);
}

}  // namespace

bool WavWriter::open(const std::string& path, int channels, int sampleRate,
                     std::string& error) {
  if (channels < 1 || channels > 2) {
    error = "WAV channels must be 1 or 2 (got " + std::to_string(channels) + ")";
    return false;
  }
  if (sampleRate <= 0) {
    error = "WAV sample rate must be positive";
    return false;
  }

  stream_.open(path, std::ios::binary | std::ios::trunc);
  if (!stream_) {
    error = "could not open " + path + " for writing";
    return false;
  }

  channels_ = channels;
  sampleRate_ = sampleRate;
  dataBytes_ = 0;

  stream_.write("RIFF", 4);
  putU32(stream_, 36);
  stream_.write("WAVE", 4);
  stream_.write("fmt ", 4);
  putU32(stream_, 16);
  putU16(stream_, 1);  // PCM
  putU16(stream_, static_cast<std::uint16_t>(channels));
  putU32(stream_, static_cast<std::uint32_t>(sampleRate));
  putU32(stream_, static_cast<std::uint32_t>(sampleRate * channels * 3));
  putU16(stream_, static_cast<std::uint16_t>(channels * 3));
  putU16(stream_, 24);
  stream_.write("data", 4);
  putU32(stream_, 0);

  return stream_.good();
}

bool WavWriter::writeFrames(const double* interleaved, std::size_t frames,
                            std::string& error) {
  if (!stream_.is_open()) {
    error = "WAV writer is not open";
    return false;
  }

  const std::size_t samples = frames * static_cast<std::size_t>(channels_);
  const std::size_t byteCount = samples * 3;
  if (dataBytes_ + byteCount > 0xFFFFFFFFULL) {
    error = "WAV would exceed the 4 GiB RIFF limit";
    return false;
  }

  std::vector<char> bytes(byteCount);

  for (std::size_t index = 0; index < samples; index += 1) {
    const double clamped = std::max(-1.0, std::min(1.0, interleaved[index]));
    const long value = std::lround(clamped * 8388607.0);
    const std::uint32_t sample = static_cast<std::uint32_t>(
        std::max(-8388608L, std::min(8388607L, value)) & 0xFFFFFF);
    bytes[index * 3 + 0] = static_cast<char>(sample & 0xFF);
    bytes[index * 3 + 1] = static_cast<char>((sample >> 8) & 0xFF);
    bytes[index * 3 + 2] = static_cast<char>((sample >> 16) & 0xFF);
  }

  stream_.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!stream_.good()) {
    error = "failed while writing WAV data";
    return false;
  }

  dataBytes_ += static_cast<std::uint64_t>(bytes.size());
  return true;
}

bool WavWriter::close(std::string& error) {
  if (!stream_.is_open()) return true;

  patchU32(stream_, 4, static_cast<std::uint32_t>(36 + dataBytes_));
  patchU32(stream_, 40, static_cast<std::uint32_t>(dataBytes_));
  stream_.close();

  if (stream_.fail() && !stream_.eof()) {
    error = "failed while closing WAV file";
    return false;
  }
  return true;
}

bool verifyWav(const std::string& path, int expectedChannels, int expectedSampleRate,
               WavInfo& info, std::string& error) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    error = "could not open " + path + " for verification";
    return false;
  }

  char header[44] = {};
  stream.read(header, sizeof(header));
  if (stream.gcount() != static_cast<std::streamsize>(sizeof(header))) {
    error = path + " is shorter than a WAV header";
    return false;
  }

  if (std::memcmp(header + 0, "RIFF", 4) != 0 ||
      std::memcmp(header + 8, "WAVE", 4) != 0 ||
      std::memcmp(header + 12, "fmt ", 4) != 0 ||
      std::memcmp(header + 36, "data", 4) != 0) {
    error = path + " is not a RIFF/WAVE PCM file";
    return false;
  }

  const std::uint16_t audioFormat = readU16(header + 20);
  const std::uint16_t channels = readU16(header + 22);
  const std::uint32_t sampleRate = readU32(header + 24);
  const std::uint32_t byteRate = readU32(header + 28);
  const std::uint16_t blockAlign = readU16(header + 32);
  const std::uint16_t bits = readU16(header + 34);
  const std::uint32_t dataBytes = readU32(header + 40);

  if (audioFormat != 1 || bits != 24) {
    error = path + " is not 24-bit PCM";
    return false;
  }
  if (expectedChannels > 0 && channels != expectedChannels) {
    error = path + " has " + std::to_string(channels) + " channel(s), expected " +
            std::to_string(expectedChannels);
    return false;
  }
  if (sampleRate != static_cast<std::uint32_t>(expectedSampleRate)) {
    error = path + " is " + std::to_string(sampleRate) + " Hz, expected " +
            std::to_string(expectedSampleRate);
    return false;
  }
  if (blockAlign != channels * 3 || byteRate != sampleRate * channels * 3) {
    error = path + " has an inconsistent WAV header";
    return false;
  }
  if (dataBytes % blockAlign != 0) {
    error = path + " has a partial frame in the data chunk";
    return false;
  }

  const std::uint64_t fileSize = std::filesystem::file_size(path);
  if (fileSize != 44 + dataBytes) {
    error = path + " has trailing bytes or a truncated data chunk";
    return false;
  }

  info.channels = channels;
  info.sampleRate = static_cast<int>(sampleRate);
  info.bitsPerSample = bits;
  info.frames = dataBytes / blockAlign;
  return true;
}

std::string hashFile(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return {};

  std::uint64_t hash = 1469598103934665603ULL;
  char buffer[65536];

  while (stream) {
    stream.read(buffer, sizeof(buffer));
    const std::streamsize read = stream.gcount();
    for (std::streamsize index = 0; index < read; index += 1) {
      hash ^= static_cast<unsigned char>(buffer[index]);
      hash *= 1099511628211ULL;
    }
  }

  std::ostringstream out;
  out << std::hex << std::setw(16) << std::setfill('0') << hash;
  return out.str();
}

std::string audioFileName(const std::string& eventSlug, const std::string& layerSlug,
                          const std::string& variationSlug) {
  return "audio/" + eventSlug + "__" + layerSlug + "__" + variationSlug + ".wav";
}

std::uint64_t outputFrameCount(double itemLength, double sourceLength,
                               double startOffset, bool loop, int sampleRate) {
  if (sampleRate <= 0) return 0;

  const double available = sourceLength - std::max(0.0, startOffset);
  if (available <= 0) return 0;

  const double requested = itemLength > 0 ? itemLength : available;
  // Source-limited lengths are floored: GetLength() rounds to seconds, while a
  // decoder hands back the last full frame only.
  const bool sourceLimited = !loop && requested >= available;
  const double duration = sourceLimited ? available : requested;
  if (duration <= 0) return 0;

  const long long frames = sourceLimited ? static_cast<long long>(std::floor(duration * sampleRate))
                                         : std::llround(duration * sampleRate);
  return frames > 0 ? static_cast<std::uint64_t>(frames) : 0;
}

}  // namespace sprout::exporting

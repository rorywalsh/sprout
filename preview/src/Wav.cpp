#include "Wav.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace sprout::preview {
namespace {

std::uint16_t readU16(const std::vector<unsigned char>& bytes, std::size_t offset,
                      bool& ok) {
  if (offset + 2 > bytes.size()) {
    ok = false;
    return 0;
  }
  return static_cast<std::uint16_t>(bytes[offset]) |
         (static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

std::uint32_t readU32(const std::vector<unsigned char>& bytes, std::size_t offset,
                      bool& ok) {
  if (offset + 4 > bytes.size()) {
    ok = false;
    return 0;
  }
  return static_cast<std::uint32_t>(bytes[offset]) |
         (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
         (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
         (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

float decodeSample(const unsigned char* bytes, int format, int bits) {
  if (format == 3) {
    float value = 0;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
  }
  if (bits == 16) {
    const std::int16_t value = static_cast<std::int16_t>(
        static_cast<std::uint16_t>(bytes[0]) |
        (static_cast<std::uint16_t>(bytes[1]) << 8));
    return static_cast<float>(value) / 32768.0f;
  }
  if (bits == 24) {
    std::int32_t value = static_cast<std::int32_t>(bytes[0]) |
                         (static_cast<std::int32_t>(bytes[1]) << 8) |
                         (static_cast<std::int32_t>(bytes[2]) << 16);
    if ((value & 0x800000) != 0) value |= ~0xFFFFFF;
    return static_cast<float>(value) / 8388608.0f;
  }
  const std::int32_t value = static_cast<std::int32_t>(
      static_cast<std::uint32_t>(bytes[0]) |
      (static_cast<std::uint32_t>(bytes[1]) << 8) |
      (static_cast<std::uint32_t>(bytes[2]) << 16) |
      (static_cast<std::uint32_t>(bytes[3]) << 24));
  return static_cast<float>(value) / 2147483648.0f;
}

}  // namespace

bool readWav(const std::string& path, WavData& output, std::string& error) {
  error.clear();
  output = WavData{};

  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    error = "could not open " + path;
    return false;
  }

  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(stream)),
                                   std::istreambuf_iterator<char>());
  if (bytes.size() < 44) {
    error = path + " is shorter than a WAV header";
    return false;
  }
  if (std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
    error = path + " is not a RIFF/WAVE file";
    return false;
  }

  bool ok = true;
  int format = 0;
  int channels = 0;
  int sampleRate = 0;
  int bits = 0;
  std::size_t dataOffset = 0;
  std::size_t dataBytes = 0;

  std::size_t offset = 12;
  while (offset + 8 <= bytes.size()) {
    const char* id = reinterpret_cast<const char*>(bytes.data() + offset);
    const std::uint32_t size = readU32(bytes, offset + 4, ok);
    if (!ok) break;
    const std::size_t payload = offset + 8;

    if (std::memcmp(id, "fmt ", 4) == 0) {
      if (size < 16 || payload + 16 > bytes.size()) {
        error = path + " has a short fmt chunk";
        return false;
      }
      format = readU16(bytes, payload, ok);
      channels = readU16(bytes, payload + 2, ok);
      sampleRate = static_cast<int>(readU32(bytes, payload + 4, ok));
      bits = readU16(bytes, payload + 14, ok);

      // WAVE_FORMAT_EXTENSIBLE stores the real sample format in the first
      // field of the SubFormat GUID. REAPER and most converters write 24-bit
      // PCM this way, so resolve it to plain PCM or float.
      if (format == 0xFFFE) {
        if (size < 40 || payload + 40 > bytes.size()) {
          error = path + " has a short WAVE_FORMAT_EXTENSIBLE fmt chunk";
          return false;
        }
        const std::uint32_t subFormat = readU32(bytes, payload + 24, ok);
        if (!ok) break;
        if (subFormat != 1 && subFormat != 3) {
          error = path + " has an unsupported extensible sub-format";
          return false;
        }
        format = static_cast<int>(subFormat);
      }
    } else if (std::memcmp(id, "data", 4) == 0) {
      dataOffset = payload;
      dataBytes = size;
      if (dataOffset + dataBytes > bytes.size()) {
        error = path + " has a truncated data chunk";
        return false;
      }
      break;
    }

    if (!ok) break;
    offset = payload + size + (size & 1U);
  }

  if (format != 1 && format != 3) {
    error = path + " is not PCM or float WAV";
    return false;
  }
  if (format == 3 && bits != 32) {
    error = path + " has unsupported float sample width";
    return false;
  }
  if (format == 1 && bits != 16 && bits != 24 && bits != 32) {
    error = path + " has unsupported PCM sample width";
    return false;
  }
  if (channels != 1 && channels != 2) {
    error = path + " must be mono or stereo";
    return false;
  }
  if (sampleRate <= 0 || dataOffset == 0 || dataBytes == 0) {
    error = path + " has no usable audio data";
    return false;
  }

  const int bytesPerSample = bits / 8;
  const std::size_t blockAlign =
      static_cast<std::size_t>(channels) * static_cast<std::size_t>(bytesPerSample);
  const std::size_t frames = dataBytes / blockAlign;
  output.channels = channels;
  output.sampleRate = sampleRate;
  output.samples.resize(frames * static_cast<std::size_t>(channels));

  for (std::size_t frame = 0; frame < frames; frame += 1) {
    for (int channel = 0; channel < channels; channel += 1) {
      const std::size_t index = dataOffset + frame * blockAlign +
                                static_cast<std::size_t>(channel) *
                                    static_cast<std::size_t>(bytesPerSample);
      output.samples[frame * static_cast<std::size_t>(channels) +
                     static_cast<std::size_t>(channel)] =
          decodeSample(bytes.data() + index, format, bits);
    }
  }

  return true;
}

}  // namespace sprout::preview

#include "AudioFile.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>

#define STB_VORBIS_HEADER_ONLY
#include "third_party/stb_vorbis.c"

#include "Wav.h"

namespace sprout::preview {
namespace {

std::string lowerExtension(const std::string& path) {
  std::string extension = std::filesystem::path(path).extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return extension;
}

std::string sniffContainer(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return {};
  char header[4] = {};
  stream.read(header, sizeof(header));
  if (stream.gcount() != static_cast<std::streamsize>(sizeof(header))) {
    return {};
  }
  return std::string(header, sizeof(header));
}

bool decodeOgg(const std::string& path, DecodedAudio& output,
               std::string& error) {
  int vorbisError = 0;
  stb_vorbis* decoder = stb_vorbis_open_filename(path.c_str(), &vorbisError, nullptr);
  if (decoder == nullptr) {
    error = "could not open Ogg Vorbis file (error " +
            std::to_string(vorbisError) + ")";
    return false;
  }

  const stb_vorbis_info info = stb_vorbis_get_info(decoder);
  if (info.channels < 1 || info.channels > 2) {
    stb_vorbis_close(decoder);
    error = "Ogg Vorbis file has " + std::to_string(info.channels) +
            " channels; only mono and stereo are supported";
    return false;
  }

  const unsigned int totalFrames =
      stb_vorbis_stream_length_in_samples(decoder);
  std::vector<float> samples(
      static_cast<std::size_t>(totalFrames) *
      static_cast<std::size_t>(info.channels));
  const int read = stb_vorbis_get_samples_float_interleaved(
      decoder, info.channels, samples.data(), static_cast<int>(samples.size()));
  stb_vorbis_close(decoder);

  if (read <= 0) {
    error = "Ogg Vorbis file produced no audio";
    return false;
  }

  samples.resize(static_cast<std::size_t>(read) *
                 static_cast<std::size_t>(info.channels));
  output.samples = std::move(samples);
  output.channels = info.channels;
  output.sampleRate = static_cast<int>(info.sample_rate);
  return true;
}

}  // namespace

bool loadAudioFile(const std::string& path, DecodedAudio& output,
                   std::string& error) {
  error.clear();
  output = DecodedAudio{};

  const auto decodeWav = [&path, &output, &error]() -> bool {
    WavData wav;
    if (!readWav(path, wav, error)) return false;
    output.samples = std::move(wav.samples);
    output.channels = wav.channels;
    output.sampleRate = wav.sampleRate;
    return true;
  };

  // Prefer the actual container over the filename extension. A mislabelled
  // file should not silently take the wrong decoder (BANK-13).
  const std::string container = sniffContainer(path);
  if (container == "OggS") return decodeOgg(path, output, error);
  if (container == "RIFF") return decodeWav();

  const std::string extension = lowerExtension(path);
  if (extension == ".ogg" || extension == ".oga") {
    return decodeOgg(path, output, error);
  }
  if (extension == ".wav" || extension == ".wave") return decodeWav();

  error = "unsupported audio format \"" + extension +
          "\"; only WAV and Ogg Vorbis are supported";
  return false;
}

}  // namespace sprout::preview

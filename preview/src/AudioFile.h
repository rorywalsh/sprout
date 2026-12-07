#pragma once

#include <string>
#include <vector>

namespace sprout::preview {

struct DecodedAudio {
  std::vector<float> samples;  // interleaved
  int channels = 0;
  int sampleRate = 0;

  double duration() const {
    if (channels <= 0 || sampleRate <= 0) return 0;
    return static_cast<double>(samples.size() / static_cast<std::size_t>(channels)) /
           static_cast<double>(sampleRate);
  }
};

/** Decode WAV or Ogg Vorbis into interleaved float samples. */
bool loadAudioFile(const std::string& path, DecodedAudio& output,
                   std::string& error);

}  // namespace sprout::preview

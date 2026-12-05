#pragma once

#include <string>
#include <vector>

namespace sprout::preview {

struct WavData {
  std::vector<float> samples;  // interleaved
  int channels = 0;
  int sampleRate = 0;

  double duration() const {
    if (channels <= 0 || sampleRate <= 0) return 0;
    return static_cast<double>(samples.size() / static_cast<std::size_t>(channels)) /
           static_cast<double>(sampleRate);
  }
};

bool readWav(const std::string& path, WavData& output, std::string& error);

}  // namespace sprout::preview

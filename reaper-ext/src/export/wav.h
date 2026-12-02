#pragma once

#include <cstdint>
#include <fstream>
#include <string>

namespace sprout::exporting {

struct WavInfo {
  int channels = 0;
  int sampleRate = 0;
  int bitsPerSample = 0;
  std::uint64_t frames = 0;
};

/** Streams interleaved float samples to a 24-bit PCM WAV file. */
class WavWriter {
 public:
  bool open(const std::string& path, int channels, int sampleRate,
            std::string& error);
  bool writeFrames(const double* interleaved, std::size_t frames,
                   std::string& error);
  bool close(std::string& error);

  bool isOpen() const { return stream_.is_open(); }

 private:
  std::ofstream stream_;
  int channels_ = 0;
  int sampleRate_ = 0;
  std::uint64_t dataBytes_ = 0;
};

/** Read and validate a 24-bit PCM WAV header; checks the file length too. */
bool verifyWav(const std::string& path, int expectedChannels, int expectedSampleRate,
               WavInfo& info, std::string& error);

/** FNV-1a 64-bit content hash as 16 lowercase hex characters. */
std::string hashFile(const std::string& path);

/** `audio/<event>__<layer>__<variation>.wav`, with forward slashes. */
std::string audioFileName(const std::string& eventSlug, const std::string& layerSlug,
                          const std::string& variationSlug);

/**
 * Frames to stage for one item. A non-looping item stops at the source end or
 * the item length, whichever comes first; a looping item repeats the source to
 * fill the item length.
 */
std::uint64_t outputFrameCount(double itemLength, double sourceLength,
                               double startOffset, bool loop, int sampleRate);

}  // namespace sprout::exporting

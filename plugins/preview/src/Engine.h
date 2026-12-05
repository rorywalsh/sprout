#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace sprout::preview {

struct Segment {
  std::string id;
  std::string name;
  double start = 0;
  double end = 0;
  bool loop = false;
};

struct AudioLayer {
  std::string id;
  std::string name;
  double startTime = 0;
  double gainLeft = 1;
  double gainRight = 1;
  std::vector<float> samples;  // interleaved
  int channels = 0;
  int sampleRate = 0;

  double duration() const {
    if (channels <= 0 || sampleRate <= 0) return 0;
    return static_cast<double>(samples.size() /
                               static_cast<std::size_t>(channels)) /
           static_cast<double>(sampleRate);
  }
};

struct BankAudio {
  std::string name;
  std::string bundlePath;
  std::string startSegmentId;
  double defaultCrossfadeSec = 0.05;
  std::vector<Segment> segments;
  std::vector<AudioLayer> layers;

  double duration() const {
    double longest = 0;
    for (const auto& layer : layers) {
      longest = std::max(longest, layer.startTime + layer.duration());
    }
    return longest;
  }

  int segmentIndex(const std::string& id) const {
    for (std::size_t index = 0; index < segments.size(); index += 1) {
      if (segments[index].id == id) return static_cast<int>(index);
    }
    return -1;
  }
};

bool loadBankAudio(const std::string& path, std::shared_ptr<BankAudio>& bank,
                   std::string& error, const std::string& eventId = {});

class PreviewEngine {
 public:
  void prepare(double sampleRate);
  bool loadBundle(const std::string& path, std::string& error);
  bool loadBundle(const std::string& path, const std::string& eventId,
                  std::string& error);
  void start();
  /** Start playback at a segment, falling back to the bank start segment. */
  void start(const std::string& segmentId);
  void stop();
  void jump(const std::string& segmentId);

  void render(float** outputs, std::size_t frames);

  nlohmann::json statusJson() const;

 private:
  struct Voice {
    bool active = false;
    int segmentIndex = -1;
    double position = 0;
    bool fadingIn = false;
    bool fadingOut = false;
    double fadeElapsed = 0;
    double fadeTotal = 0;
  };

  void startRequestedVoice(int segmentIndex);
  void startJump(int segmentIndex);
  std::shared_ptr<const BankAudio> bankSnapshot() const;

  std::shared_ptr<const BankAudio> bank_;
  double hostSampleRate_ = 48000;
  Voice voices_[2];
  int activeVoice_ = -1;

  std::atomic<bool> bankChanged_{false};
  std::atomic<bool> startRequested_{false};
  std::atomic<bool> stopRequested_{false};
  std::atomic<bool> jumpRequested_{false};
  std::atomic<int> pendingSegment_{-1};
  std::atomic<int> pendingStartSegment_{-1};
  std::atomic<int> activeSegmentIndex_{-1};
  std::atomic<bool> playing_{false};
};

}  // namespace sprout::preview

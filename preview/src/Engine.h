#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace sprout::preview {

class ProviderRegistry;
struct BankRuntime;

struct Segment {
  std::string id;
  std::string name;
  double start = 0;
  double end = 0;
  bool loop = false;
};

/** One standard or provider-backed processor from the bank. */
struct FxSpec {
  std::string id;
  std::string type;
  bool provider = false;
  std::string providerId;
  bool bypass = false;
  std::map<std::string, double> params;
};

struct GroupBus {
  std::string id;
  std::string name;
  double gainDb = 0;
  double pan = 0;
  std::vector<FxSpec> fx;
};

struct ParameterBinding {
  std::string id;
  std::string name;
  std::string label;
  double defaultValue = 0;
  double min = 0;
  double max = 1;
  std::string scope;
  std::string groupId;
  std::string layerId;
  std::string fxId;
  std::string property;
  std::string providerParam;
  std::shared_ptr<std::atomic<float>> value;
};

/** One realised scatter spawn inside a layer pass. */
struct ScatterSpawn {
  double at = 0;
  int variation = 0;
  double pan = 0;
  double gainDb = 0;
  double pitchSemitones = 0;
};

/** One item in a variation pool (the bank's `playlist`). */
struct AudioVariation {
  std::string id;
  std::string name;
  std::string group;
  std::vector<float> samples;  // interleaved
  int channels = 0;
  int sampleRate = 0;
  double weight = 1;
  double gainDb = 0;
  bool muted = false;
  double fadeInSec = 0;
  double fadeOutSec = 0;
  int fadeInShape = 1;
  int fadeOutShape = 1;

  double duration() const {
    if (channels <= 0 || sampleRate <= 0) return 0;
    return static_cast<double>(samples.size() /
                               static_cast<std::size_t>(channels)) /
           static_cast<double>(sampleRate);
  }
};

struct AudioLayer {
  std::string id;
  std::string name;
  std::string groupId;
  int groupIndex = -1;
  double startTime = 0;
  double gainDb = 0;
  double pan = 0;
  double gainLeft = 1;
  double gainRight = 1;
  /** Fades for a single-file audio layer. */
  double fadeInSec = 0;
  double fadeOutSec = 0;
  int fadeInShape = 1;
  int fadeOutShape = 1;
  std::vector<float> samples;  // interleaved
  int channels = 0;
  int sampleRate = 0;
  /** Variation pool. Empty for a single-file layer or a scatter layer. */
  std::string playlistMode = "random";
  bool avoidImmediateRepeat = true;
  std::string playlistSelector;
  std::string playlistDefaultGroup;
  std::vector<AudioVariation> variations;

  /** Scatter layer settings (SCT-1…SCT-10). */
  bool scatter = false;
  double scatterDuration = 0;
  double scatterSpawnRate = 4;
  double scatterSpawnRateRandom = 0.25;
  int scatterMaxSpawnCount = 0;
  int scatterMaxConcurrent = 8;
  bool scatterAvoidRepeat = true;
  double scatterCooldownSec = 0;
  double scatterPanSpread = 0.5;
  double scatterGainRandomDb = 0;
  double scatterPitchRandomSemitones = 0;

  double duration() const {
    if (scatter) {
      if (scatterDuration > 0) return scatterDuration;
      double longest = 0;
      for (const auto& variation : variations) {
        longest = std::max(longest, variation.duration());
      }
      return longest;
    }
    if (!variations.empty()) {
      double longest = 0;
      for (const auto& variation : variations) {
        longest = std::max(longest, variation.duration());
      }
      return longest;
    }
    if (channels <= 0 || sampleRate <= 0) return 0;
    return static_cast<double>(samples.size() /
                               static_cast<std::size_t>(channels)) /
           static_cast<double>(sampleRate);
  }
};

struct BankAudio {
  std::string name;
  std::string eventId;
  std::string bundlePath;
  std::string type = "action";
  double cooldownSec = 0;
  std::string startSegmentId;
  double defaultCrossfadeSec = 0.05;
  std::vector<Segment> segments;
  std::vector<AudioLayer> layers;
  std::vector<GroupBus> groups;
  std::vector<FxSpec> masterFx;
  std::vector<ParameterBinding> parameters;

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
  PreviewEngine();
  ~PreviewEngine();

  PreviewEngine(const PreviewEngine&) = delete;
  PreviewEngine& operator=(const PreviewEngine&) = delete;

  void prepare(double sampleRate, uint32_t maxBlockSize = 512);

  /** Provider registry used when loading a bank. Must outlive the engine. */
  void setProviderRegistry(ProviderRegistry* registry);

  bool loadBundle(const std::string& path, std::string& error);
  bool loadBundle(const std::string& path, const std::string& eventId,
                  std::string& error);
  void start();
  /** Start playback at a segment, falling back to the bank start segment. */
  void start(const std::string& segmentId);
  void stop();
  void jump(const std::string& segmentId);

  void render(float** outputs, std::size_t frames);

  /** Apply a bank parameter by public name. Returns false when unknown. */
  bool setParameter(const std::string& name, float value);

  /** Set a trigger selector argument for playlist variation groups (PLA-8…PLA-11). */
  bool setSelector(const std::string& name, const std::string& value);

  /**
   * Apply event/group/layer gain and pan from a live authoring snapshot
   * without reloading audio or restarting playback. Used to mirror REAPER
   * track faders into a running preview.
   */
  bool applyLiveMix(const nlohmann::json& mix);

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
    int pass = 0;
    /** Spawn schedule per bank layer for this voice pass. */
    std::vector<std::vector<ScatterSpawn>> scatter;
  };

  void startRequestedVoice(int segmentIndex);
  void startJump(int segmentIndex);
  void planScatterVoice(Voice& voice, const BankAudio& bank, int segmentIndex);
  std::shared_ptr<const BankAudio> bankSnapshot() const;
  std::shared_ptr<BankRuntime> runtimeSnapshot() const;

  using SelectorMap = std::map<std::string, std::string>;
  std::shared_ptr<const SelectorMap> selectorsSnapshot() const;

  std::shared_ptr<const BankAudio> bank_;
  std::shared_ptr<BankRuntime> runtime_;
  std::shared_ptr<const SelectorMap> selectors_;
  ProviderRegistry* providerRegistry_ = nullptr;
  double hostSampleRate_ = 48000;
  uint32_t maxBlockSize_ = 512;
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

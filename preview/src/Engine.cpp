#include "Engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <utility>

#include "AudioFile.h"
#include "audio/Fx.h"
#include "provider/ProviderRegistry.h"

namespace sprout::preview {
namespace {

constexpr double kPi = 3.14159265358979323846;

double numberValue(const nlohmann::json& object, const char* key,
                   double fallback) {
  if (!object.contains(key) || !object[key].is_number()) return fallback;
  return object[key].get<double>();
}

std::vector<FxSpec> parseStandardFx(const nlohmann::json& owner) {
  std::vector<FxSpec> specs;
  if (!owner.contains("fx") || !owner["fx"].is_array()) return specs;
  for (const auto& entry : owner["fx"]) {
    if (!entry.is_object()) continue;
    FxSpec spec;
    spec.id = entry.value("id", "");
    spec.type = entry.value("type", "");
    spec.bypass = entry.value("bypass", false);
    if (entry.contains("params") && entry["params"].is_object()) {
      for (const auto& parameter : entry["params"].items()) {
        if (parameter.value().is_number()) {
          spec.params[parameter.key()] = parameter.value().get<double>();
        }
      }
    }
    if (!spec.id.empty() && !spec.type.empty()) specs.push_back(std::move(spec));
  }
  return specs;
}

void appendExtensionsFx(const nlohmann::json& owner, std::vector<FxSpec>& specs) {
  if (!owner.contains("extensions") || !owner["extensions"].is_object()) return;
  for (const auto& vendor : owner["extensions"].items()) {
    if (!vendor.value().is_object()) continue;
    if (!vendor.value().contains("fx") || !vendor.value()["fx"].is_array()) {
      continue;
    }
    for (const auto& entry : vendor.value()["fx"]) {
      if (!entry.is_object()) continue;
      FxSpec spec;
      spec.id = entry.value("id", "");
      spec.provider = true;
      spec.providerId = entry.value("provider", "");
      spec.bypass = entry.value("bypass", false);
      if (entry.contains("params") && entry["params"].is_object()) {
        for (const auto& parameter : entry["params"].items()) {
          if (parameter.value().is_number()) {
            spec.params[parameter.key()] = parameter.value().get<double>();
          }
        }
      }
      if (!spec.id.empty() && !spec.providerId.empty()) {
        specs.push_back(std::move(spec));
      }
    }
  }
}

void appendParameters(const nlohmann::json& owner,
                      std::vector<ParameterBinding>& parameters) {
  if (!owner.contains("parameters") || !owner["parameters"].is_array()) return;
  for (const auto& entry : owner["parameters"]) {
    if (!entry.is_object()) continue;
    ParameterBinding binding;
    binding.id = entry.value("id", "");
    binding.name = entry.value("name", "");
    binding.label = entry.value("label", binding.name);
    binding.defaultValue = numberValue(entry, "defaultValue", 0);
    binding.min = numberValue(entry, "min", 0);
    binding.max = numberValue(entry, "max", 1);
    if (entry.contains("target") && entry["target"].is_object()) {
      const auto& target = entry["target"];
      binding.scope = target.value("scope", "");
      binding.groupId = target.value("groupId", "");
      binding.layerId = target.value("layerId", "");
      binding.fxId = target.value("fxId", "");
      binding.property = target.value("property", "");
      binding.providerParam = target.value("providerParam", "");
    }
    binding.value = std::make_shared<std::atomic<float>>(
        static_cast<float>(std::clamp(binding.defaultValue, binding.min,
                                      binding.max)));
    if (!binding.name.empty()) parameters.push_back(std::move(binding));
  }
}

bool loadAudioRelative(const std::filesystem::path& bankPath,
                       const std::string& relative, DecodedAudio& audio,
                       std::string& error) {
  std::filesystem::path audioPath(relative);
  if (audioPath.is_relative()) audioPath = bankPath.parent_path() / audioPath;
  if (!loadAudioFile(audioPath.string(), audio, error)) {
    error = audioPath.string() + ": " + error;
    return false;
  }
  return true;
}

}  // namespace

namespace {

struct GroupRuntime {
  const GroupBus* definition = nullptr;
  FxChain chain;
  std::vector<float> left;
  std::vector<float> right;
};

/** Per-layer variation-pool state (PLA-6). Shared by all voices. */
struct PlaylistRuntime {
  std::vector<int> shuffleDeck;
  std::size_t roundRobinCursor = 0;
  int lastPick = -1;
};

}  // namespace

struct BankRuntime {
  std::shared_ptr<const BankAudio> bank;

  struct ParameterRuntime {
    enum class Kind {
      Unsupported,
      FxStandard,
      FxProvider,
      EventGain,
      EventPan,
      GroupGain,
      GroupPan,
      LayerGain,
      LayerPan,
    };

    const ParameterBinding* binding = nullptr;
    Kind kind = Kind::Unsupported;
    bool master = true;
    int groupIndex = -1;
    int layerIndex = -1;
    int providerIndex = -1;
    std::string property;
    std::string targetLabel;
    bool supported = false;
    float applied = 0;
  };

  std::vector<GroupRuntime> groups;
  FxChain master;
  std::vector<float> masterLeft;
  std::vector<float> masterRight;
  double eventGainDb = 0;
  double eventPan = 0;
  std::vector<double> groupGainDb;
  std::vector<double> groupPan;
  std::vector<double> layerGainDb;
  std::vector<double> layerPan;
  std::vector<double> layerGainLeft;
  std::vector<double> layerGainRight;
  /** Live item-gain overrides, indexed by layer then variation. */
  std::vector<std::vector<double>> variationGainDb;
  std::vector<ParameterRuntime> parameters;
  std::vector<std::string> errors;
  /** Variation-pool selection state, keyed by resolved group per bank layer. */
  std::vector<std::map<std::string, PlaylistRuntime>> playlists;
  /** Selected variation indices per layer, one vector per voice (PLA-10). */
  std::array<std::vector<std::vector<int>>, 2> voiceSelections;
  /** Monotonic audition clock used for event cooldowns, in seconds. */
  double clock = 0;
  double lastEventStart = -1e9;
  bool lastTriggerRejected = false;
  std::mt19937 rng{std::random_device{}()};
};

namespace {

void computeLayerGain(const AudioLayer& layer, double gainDb, double pan,
                      double& leftGain, double& rightGain) {
  const double gain = std::pow(10.0, gainDb / 20.0);
  pan = std::clamp(pan, -1.0, 1.0);
  if (layer.channels == 1) {
    const double angle = (pan + 1.0) * kPi * 0.25;
    leftGain = gain * std::cos(angle);
    rightGain = gain * std::sin(angle);
  } else {
    leftGain = gain * (pan > 0.0 ? 1.0 - pan : 1.0);
    rightGain = gain * (pan < 0.0 ? 1.0 + pan : 1.0);
  }
}

double variationGainValue(const BankRuntime* runtime, std::size_t layerIndex,
                          std::size_t variationIndex, double fallback) {
  if (runtime != nullptr && layerIndex < runtime->variationGainDb.size() &&
      variationIndex < runtime->variationGainDb[layerIndex].size()) {
    return runtime->variationGainDb[layerIndex][variationIndex];
  }
  return fallback;
}

double fadeShapeGain(double progress, int shape) {
  progress = std::clamp(progress, 0.0, 1.0);
  if (shape == 0) return progress;
  // REAPER's default "smooth" shape. Other shapes fall back to this.
  return 0.5 - 0.5 * std::cos(kPi * progress);
}

double itemFadeGain(double position, double duration, double fadeInSec,
                    double fadeOutSec, int fadeInShape, int fadeOutShape) {
  double gain = 1.0;
  if (fadeInSec > 0.0 && position < fadeInSec) {
    gain *= fadeShapeGain(position / fadeInSec, fadeInShape);
  }
  if (fadeOutSec > 0.0 && position > duration - fadeOutSec) {
    gain *= fadeShapeGain(std::max(0.0, duration - position) / fadeOutSec,
                          fadeOutShape);
  }
  return gain;
}

int weightedPick(const std::vector<int>& candidates, const AudioLayer& layer,
                 std::mt19937& rng) {
  if (candidates.empty()) return -1;

  double total = 0;
  for (const int index : candidates) {
    if (index >= 0 && index < static_cast<int>(layer.variations.size())) {
      total += std::max(0.0, layer.variations[index].weight);
    }
  }
  if (total <= 0) return candidates.front();

  std::uniform_real_distribution<double> distribution(0.0, total);
  double value = distribution(rng);
  for (const int index : candidates) {
    if (index < 0 || index >= static_cast<int>(layer.variations.size())) {
      continue;
    }
    value -= std::max(0.0, layer.variations[index].weight);
    if (value <= 0) return index;
  }
  return candidates.back();
}

void refillShuffle(const AudioLayer& layer, PlaylistRuntime& state,
                   const std::vector<int>& eligible, std::mt19937& rng) {
  std::vector<int> pool = eligible;

  std::vector<int> deck;
  deck.reserve(pool.size());
  while (!pool.empty()) {
    const int pick = weightedPick(pool, layer, rng);
    if (pick < 0) break;
    deck.push_back(pick);
    pool.erase(std::find(pool.begin(), pool.end(), pick));
  }

  if (layer.avoidImmediateRepeat && deck.size() > 1 &&
      deck.front() == state.lastPick) {
    std::uniform_int_distribution<std::size_t> distribution(1,
                                                            deck.size() - 1);
    std::swap(deck.front(), deck[distribution(rng)]);
  }
  state.shuffleDeck = std::move(deck);
}

int selectVariation(const AudioLayer& layer, PlaylistRuntime& state,
                    const std::vector<int>& eligible, std::mt19937& rng) {
  const int count = static_cast<int>(eligible.size());
  if (count <= 0) return -1;

  int chosen = -1;
  if (layer.playlistMode == "round_robin") {
    const int position = static_cast<int>(state.roundRobinCursor % count);
    chosen = eligible[static_cast<std::size_t>(position)];
    state.roundRobinCursor =
        static_cast<std::size_t>((position + 1) % count);
  } else if (layer.playlistMode == "shuffle") {
    if (state.shuffleDeck.empty()) {
      refillShuffle(layer, state, eligible, rng);
    } else if (layer.avoidImmediateRepeat && state.shuffleDeck.size() > 1 &&
               state.shuffleDeck.front() == state.lastPick) {
      std::uniform_int_distribution<std::size_t> distribution(
          1, state.shuffleDeck.size() - 1);
      std::swap(state.shuffleDeck.front(),
                state.shuffleDeck[distribution(rng)]);
    }

    chosen = state.shuffleDeck.front();
    state.shuffleDeck.erase(state.shuffleDeck.begin());
  } else {
    // PLA-2: weighted random, with avoid-immediate-repeat when possible.
    std::vector<int> candidates = eligible;
    if (layer.avoidImmediateRepeat && candidates.size() > 1) {
      candidates.erase(
          std::remove(candidates.begin(), candidates.end(), state.lastPick),
          candidates.end());
    }
    chosen = weightedPick(candidates, layer, rng);
    if (chosen < 0) chosen = weightedPick(eligible, layer, rng);
  }

  if (chosen < 0) chosen = eligible.front();
  state.lastPick = chosen;
  return chosen;
}

struct ResolvedVariationGroup {
  std::vector<int> indices;
  std::string key;
  std::string fallbackFrom;
};

ResolvedVariationGroup resolveVariationGroup(
    const AudioLayer& layer,
    const std::map<std::string, std::string>* selectors) {
  ResolvedVariationGroup resolved;
  const auto allIndices = [&layer]() {
    std::vector<int> result;
    result.reserve(layer.variations.size());
    for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
      result.push_back(static_cast<int>(index));
    }
    return result;
  };

  if (layer.playlistSelector.empty()) {
    resolved.indices = allIndices();
    return resolved;
  }

  std::set<std::string> groups;
  for (const AudioVariation& variation : layer.variations) {
    if (!variation.group.empty()) groups.insert(variation.group);
  }

  std::string requested;
  if (selectors != nullptr) {
    const auto found = selectors->find(layer.playlistSelector);
    if (found != selectors->end()) requested = found->second;
  }
  if (!requested.empty() && groups.find(requested) == groups.end()) {
    resolved.fallbackFrom = requested;
  }

  const auto filterGroup = [&](const std::string& group) {
    for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
      if (layer.variations[index].group == group) {
        resolved.indices.push_back(static_cast<int>(index));
      }
    }
  };

  if (!requested.empty() && groups.find(requested) != groups.end()) {
    resolved.key = requested;
    filterGroup(requested);
    return resolved;
  }
  if (!layer.playlistDefaultGroup.empty() &&
      groups.find(layer.playlistDefaultGroup) != groups.end()) {
    resolved.key = layer.playlistDefaultGroup;
    filterGroup(layer.playlistDefaultGroup);
    return resolved;
  }
  for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
    if (layer.variations[index].group.empty()) {
      resolved.indices.push_back(static_cast<int>(index));
    }
  }
  return resolved;
}

std::uint32_t stableSeed(const std::string& text, std::uint32_t salt) {
  std::uint32_t value = 2166136261u ^ salt;
  for (const unsigned char character : text) {
    value ^= character;
    value *= 16777619u;
  }
  return value;
}

void selectVoiceVariations(
    const std::shared_ptr<const BankAudio>& bank,
    const std::shared_ptr<BankRuntime>& runtime,
    std::vector<std::vector<int>>& selection,
    const std::map<std::string, std::string>* selectors) {
  selection.assign(bank->layers.size(), {});
  if (runtime == nullptr) return;

  for (std::size_t index = 0; index < bank->layers.size(); index += 1) {
    const AudioLayer& layer = bank->layers[index];
    if (layer.scatter || layer.variations.empty()) continue;
    if (index >= runtime->playlists.size()) continue;

    const ResolvedVariationGroup resolved =
        resolveVariationGroup(layer, selectors);
    if (resolved.indices.empty()) {
      selection[index].clear();
      continue;
    }
    if (layer.playlistMode == "concurrent") {
      selection[index] = resolved.indices;
      continue;
    }

    PlaylistRuntime& state = runtime->playlists[index][resolved.key];
    const int chosen =
        selectVariation(layer, state, resolved.indices, runtime->rng);
    if (chosen >= 0) selection[index].push_back(chosen);
  }
}

bool prepareRuntime(const std::shared_ptr<const BankAudio>& bank,
                    ProviderRegistry* registry, double sampleRate,
                    uint32_t maxBlockSize, std::shared_ptr<BankRuntime>& out) {
  auto runtime = std::make_shared<BankRuntime>();
  runtime->bank = bank;
  runtime->masterLeft.assign(maxBlockSize, 0.0f);
  runtime->masterRight.assign(maxBlockSize, 0.0f);

  runtime->groups.reserve(bank->groups.size());
  for (const GroupBus& group : bank->groups) {
    GroupRuntime groupRuntime;
    groupRuntime.definition = &group;
    groupRuntime.chain.prepare(group.fx, registry, sampleRate, maxBlockSize,
                               runtime->errors);
    groupRuntime.left.assign(maxBlockSize, 0.0f);
    groupRuntime.right.assign(maxBlockSize, 0.0f);
    runtime->groups.push_back(std::move(groupRuntime));
  }

  runtime->master.prepare(bank->masterFx, registry, sampleRate, maxBlockSize,
                          runtime->errors);

  runtime->groupGainDb.resize(bank->groups.size());
  runtime->groupPan.resize(bank->groups.size());
  for (std::size_t index = 0; index < bank->groups.size(); index += 1) {
    runtime->groupGainDb[index] = bank->groups[index].gainDb;
    runtime->groupPan[index] = bank->groups[index].pan;
  }

  runtime->layerGainDb.resize(bank->layers.size());
  runtime->layerPan.resize(bank->layers.size());
  runtime->layerGainLeft.resize(bank->layers.size());
  runtime->layerGainRight.resize(bank->layers.size());
  runtime->variationGainDb.resize(bank->layers.size());
  for (std::size_t index = 0; index < bank->layers.size(); index += 1) {
    runtime->layerGainDb[index] = bank->layers[index].gainDb;
    runtime->layerPan[index] = bank->layers[index].pan;
    computeLayerGain(bank->layers[index], runtime->layerGainDb[index],
                     runtime->layerPan[index],
                     runtime->layerGainLeft[index],
                     runtime->layerGainRight[index]);
    runtime->variationGainDb[index].resize(
        bank->layers[index].variations.size());
    for (std::size_t variationIndex = 0;
         variationIndex < bank->layers[index].variations.size();
         variationIndex += 1) {
      runtime->variationGainDb[index][variationIndex] =
          bank->layers[index].variations[variationIndex].gainDb;
    }
  }

  runtime->playlists.resize(bank->layers.size());
  for (auto& selection : runtime->voiceSelections) {
    selection.assign(bank->layers.size(), {});
  }

  for (const ParameterBinding& binding : bank->parameters) {
    BankRuntime::ParameterRuntime parameter;
    parameter.binding = &binding;
    parameter.applied = binding.value != nullptr ? binding.value->load()
                                                 : (float)binding.defaultValue;

    FxChain* chain = nullptr;
    std::string groupLabel = "Master";
    if (binding.scope == "fx") {
      const std::string groupId =
          binding.groupId.empty() ? "master" : binding.groupId;
      if (groupId == "master") {
        chain = &runtime->master;
      } else {
        for (std::size_t index = 0; index < runtime->groups.size(); index += 1) {
          if (runtime->groups[index].definition != nullptr &&
              runtime->groups[index].definition->id == groupId) {
            parameter.master = false;
            parameter.groupIndex = static_cast<int>(index);
            chain = &runtime->groups[index].chain;
            groupLabel = runtime->groups[index].definition->name;
            break;
          }
        }
      }

      if (chain != nullptr && chain->hasProcessor(binding.fxId)) {
        parameter.targetLabel =
            groupLabel + " / " + chain->processorLabel(binding.fxId) + " / " +
            (binding.providerParam.empty() ? binding.property
                                           : binding.providerParam);
        if (!binding.providerParam.empty()) {
          const ProviderManifest* manifest =
              chain->providerManifest(binding.fxId);
          if (manifest != nullptr) {
            for (std::size_t index = 0; index < manifest->parameters.size();
                 index += 1) {
              if (manifest->parameters[index].id == binding.providerParam) {
                parameter.kind = BankRuntime::ParameterRuntime::Kind::FxProvider;
                parameter.providerIndex = static_cast<int>(index);
                parameter.supported = true;
                break;
              }
            }
          }
          if (!parameter.supported) {
            runtime->errors.push_back("parameter \"" + binding.name +
                                      "\" provider parameter \"" +
                                      binding.providerParam +
                                      "\" is unavailable");
          }
        } else {
          parameter.kind = BankRuntime::ParameterRuntime::Kind::FxStandard;
          parameter.property = binding.property;
          parameter.supported = !binding.property.empty();
        }
      } else {
        runtime->errors.push_back("parameter \"" + binding.name +
                                  "\" FX target is unavailable");
      }
    } else if (binding.scope == "event") {
      if (binding.property == "gainDb") {
        parameter.kind = BankRuntime::ParameterRuntime::Kind::EventGain;
        parameter.supported = true;
        parameter.targetLabel = "Event / gainDb";
      } else if (binding.property == "pan") {
        parameter.kind = BankRuntime::ParameterRuntime::Kind::EventPan;
        parameter.supported = true;
        parameter.targetLabel = "Event / pan";
      } else {
        runtime->errors.push_back("parameter \"" + binding.name +
                                  "\" event property \"" + binding.property +
                                  "\" is not supported in preview yet");
      }
    } else if (binding.scope == "group") {
      for (std::size_t index = 0; index < runtime->groups.size(); index += 1) {
        if (runtime->groups[index].definition != nullptr &&
            runtime->groups[index].definition->id == binding.groupId) {
          parameter.groupIndex = static_cast<int>(index);
          const std::string name = runtime->groups[index].definition->name;
          if (binding.property == "gainDb") {
            parameter.kind = BankRuntime::ParameterRuntime::Kind::GroupGain;
            parameter.supported = true;
            parameter.targetLabel = "Group " + name + " / gainDb";
          } else if (binding.property == "pan") {
            parameter.kind = BankRuntime::ParameterRuntime::Kind::GroupPan;
            parameter.supported = true;
            parameter.targetLabel = "Group " + name + " / pan";
          }
          break;
        }
      }
      if (!parameter.supported) {
        runtime->errors.push_back("parameter \"" + binding.name +
                                  "\" group target is unavailable");
      }
    } else if (binding.scope == "layer") {
      for (std::size_t index = 0; index < bank->layers.size(); index += 1) {
        if (bank->layers[index].id != binding.layerId) continue;
        parameter.layerIndex = static_cast<int>(index);
        const std::string name = bank->layers[index].name.empty()
                                     ? bank->layers[index].id
                                     : bank->layers[index].name;
        if (binding.property == "gainDb") {
          parameter.kind = BankRuntime::ParameterRuntime::Kind::LayerGain;
          parameter.supported = true;
          parameter.targetLabel = "Layer " + name + " / gainDb";
        } else if (binding.property == "pan") {
          parameter.kind = BankRuntime::ParameterRuntime::Kind::LayerPan;
          parameter.supported = true;
          parameter.targetLabel = "Layer " + name + " / pan";
        }
        break;
      }
      if (!parameter.supported) {
        runtime->errors.push_back("parameter \"" + binding.name +
                                  "\" layer target is unavailable");
      }
    } else {
      parameter.targetLabel =
          binding.scope.empty() ? "Unsupported" : binding.scope;
      runtime->errors.push_back("parameter \"" + binding.name + "\" scope \"" +
                                binding.scope +
                                "\" is not supported in preview yet");
    }

    runtime->parameters.push_back(std::move(parameter));
  }

  out = std::move(runtime);
  return true;
}

}  // namespace

void PreviewEngine::planScatterVoice(Voice& voice, const BankAudio& bank,
                                     int segmentIndex) {
  voice.scatter.assign(bank.layers.size(), {});
  if (segmentIndex < 0 ||
      segmentIndex >= static_cast<int>(bank.segments.size())) {
    return;
  }
  const Segment segment = bank.segments[static_cast<std::size_t>(segmentIndex)];

  for (std::size_t layerIndex = 0; layerIndex < bank.layers.size();
       layerIndex += 1) {
    const AudioLayer& layer = bank.layers[layerIndex];
    if (!layer.scatter || layer.variations.empty() ||
        layer.scatterSpawnRate <= 0) {
      continue;
    }

    const double start = std::max(layer.startTime, segment.start);
    double end = segment.end;
    if (layer.scatterDuration > 0) {
      end = std::min(end, layer.startTime + layer.scatterDuration);
    }
    if (start >= end) continue;

    std::mt19937 rng(stableSeed(bank.eventId + "|" + layer.id,
                                static_cast<std::uint32_t>(voice.pass) * 2654435761u +
                                    static_cast<std::uint32_t>(layerIndex)));
    std::uniform_real_distribution<double> uniform(0.0, 1.0);

    const double interval = 1.0 / layer.scatterSpawnRate;
    const int maxCount = layer.scatterMaxSpawnCount;
    std::vector<double> lastStart(layer.variations.size(), -1e9);
    std::vector<double> activeUntil;
    std::vector<ScatterSpawn>& spawns = voice.scatter[layerIndex];
    int lastPick = -1;
    int planned = 0;
    double time = start;

    while (maxCount == 0 || planned < maxCount) {
      const double jitter =
          (uniform(rng) * 2.0 - 1.0) * layer.scatterSpawnRateRandom * interval;
      time += std::max(0.01, interval + jitter);
      if (time >= end - 1e-9) break;

      std::vector<int> candidates;
      for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
        if (layer.scatterAvoidRepeat &&
            static_cast<int>(index) == lastPick) {
          continue;
        }
        if (layer.scatterCooldownSec > 0 &&
            time - lastStart[index] < layer.scatterCooldownSec) {
          continue;
        }
        candidates.push_back(static_cast<int>(index));
      }
      if (candidates.empty()) {
        for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
          if (layer.scatterAvoidRepeat && layer.variations.size() > 1 &&
              static_cast<int>(index) == lastPick) {
            continue;
          }
          candidates.push_back(static_cast<int>(index));
        }
      }
      if (candidates.empty()) break;

      double totalWeight = 0;
      for (const int index : candidates) {
        totalWeight += std::max(0.0, layer.variations[index].weight);
      }
      int pick = candidates.front();
      if (totalWeight > 0) {
        double value = uniform(rng) * totalWeight;
        for (const int index : candidates) {
          value -= std::max(0.0, layer.variations[index].weight);
          if (value <= 0) {
            pick = index;
            break;
          }
        }
      }

      const double pan = (uniform(rng) * 2.0 - 1.0) * layer.scatterPanSpread;
      const double gainDb = -uniform(rng) * layer.scatterGainRandomDb;
      const double pitch =
          (uniform(rng) * 2.0 - 1.0) * layer.scatterPitchRandomSemitones;

      lastStart[static_cast<std::size_t>(pick)] = time;
      lastPick = pick;
      planned += 1;

      activeUntil.erase(
          std::remove_if(activeUntil.begin(), activeUntil.end(),
                         [time](double until) { return until <= time; }),
          activeUntil.end());
      if (static_cast<int>(activeUntil.size()) >= layer.scatterMaxConcurrent) {
        continue;
      }

      const double duration = layer.variations[static_cast<std::size_t>(pick)].duration();
      if (duration <= 0) continue;
      activeUntil.push_back(time + duration);

      ScatterSpawn spawn;
      spawn.at = time;
      spawn.variation = pick;
      spawn.pan = pan;
      spawn.gainDb = gainDb;
      spawn.pitchSemitones = pitch;
      spawns.push_back(spawn);
    }
  }
}

bool loadBankAudio(const std::string& path, std::shared_ptr<BankAudio>& out,
                   std::string& error, const std::string& eventId) {
  error.clear();
  out.reset();

  std::filesystem::path bankPath(path);
  if (std::filesystem::is_directory(bankPath)) {
    bankPath /= "bank.json";
  }
  if (!std::filesystem::exists(bankPath)) {
    error = "no bank.json at " + bankPath.string();
    return false;
  }

  std::ifstream stream(bankPath);
  if (!stream) {
    error = "could not open " + bankPath.string();
    return false;
  }

  nlohmann::json root;
  try {
    stream >> root;
  } catch (const std::exception& exception) {
    error = "could not parse " + bankPath.string() + ": " + exception.what();
    return false;
  }

  if (!root.contains("events") || !root["events"].is_array() ||
      root["events"].empty()) {
    error = bankPath.string() + " has no events";
    return false;
  }

  const nlohmann::json* event = nullptr;
  if (!eventId.empty()) {
    for (const auto& candidate : root["events"]) {
      if (candidate.value("id", "") == eventId) {
        event = &candidate;
        break;
      }
    }
    if (event == nullptr) {
      error = "the bank has no event \"" + eventId + "\"";
      return false;
    }
  }
  if (event == nullptr) {
    for (const auto& candidate : root["events"]) {
      if (candidate.value("type", "") == "timeline") {
        event = &candidate;
        break;
      }
    }
  }
  if (event == nullptr) event = &root["events"].front();
  if (!event->contains("layers") || !(*event)["layers"].is_array() ||
      (*event)["layers"].empty()) {
    error = "the event has no layers";
    return false;
  }

  auto bank = std::make_shared<BankAudio>();
  bank->name = event->value("name", root.value("name", "Sprout event"));
  bank->eventId = event->value("id", "");
  bank->bundlePath = bankPath.string();
  bank->type = event->value("type", "action");
  bank->cooldownSec = std::max(0.0, event->value("cooldownSec", 0.0));
  bank->defaultCrossfadeSec =
      std::clamp(event->value("defaultCrossfadeSec", 0.05), 0.0, 10.0);
  bank->startSegmentId = event->value("startSegmentId", "");

  if (event->contains("segments") && (*event)["segments"].is_array()) {
    for (const auto& segmentJson : (*event)["segments"]) {
      Segment segment;
      segment.id = segmentJson.value("id", "");
      segment.name = segmentJson.value("name", segment.id);
      segment.start = segmentJson.value("start", 0.0);
      segment.end = segmentJson.value("end", 0.0);
      segment.loop = segmentJson.value("loop", false);
      if (!segment.id.empty() && segment.end > segment.start) {
        bank->segments.push_back(std::move(segment));
      }
    }
  }

  bank->masterFx = parseStandardFx(*event);
  appendExtensionsFx(*event, bank->masterFx);
  appendParameters(root, bank->parameters);
  appendParameters(*event, bank->parameters);

  std::map<std::string, int> groupIndexById;
  if (event->contains("groups") && (*event)["groups"].is_array()) {
    for (const auto& groupJson : (*event)["groups"]) {
      if (!groupJson.is_object()) continue;
      GroupBus group;
      group.id = groupJson.value("id", "");
      if (group.id.empty()) continue;
      group.name = groupJson.value("name", group.id);
      group.gainDb = groupJson.value("gainDb", 0.0);
      group.pan = std::clamp(groupJson.value("pan", 0.0), -1.0, 1.0);
      group.fx = parseStandardFx(groupJson);
      appendExtensionsFx(groupJson, group.fx);
      groupIndexById[group.id] = static_cast<int>(bank->groups.size());
      bank->groups.push_back(std::move(group));
    }
  }

  for (const auto& layerJson : (*event)["layers"]) {
    if (!layerJson.is_object()) continue;

    AudioLayer layer;
    layer.id = layerJson.value("id", "");
    layer.name = layerJson.value("name", layer.id);
    layer.startTime = layerJson.value("startTime", 0.0);
    layer.groupId = layerJson.value("groupId", "");
    const auto groupIndex = groupIndexById.find(layer.groupId);
    if (groupIndex != groupIndexById.end()) layer.groupIndex = groupIndex->second;

    const bool hasScatter =
        layerJson.contains("scatter") && layerJson["scatter"].is_object();
    const bool hasPlaylist =
        !hasScatter && layerJson.contains("playlist") &&
        layerJson["playlist"].is_object();
    if (hasScatter) {
      const auto& scatter = layerJson["scatter"];
      layer.scatter = true;
      layer.scatterDuration =
          std::max(0.0, layerJson.value("duration", 0.0));
      layer.scatterSpawnRate =
          std::clamp(scatter.value("spawnRate", 4.0), 0.0, 50.0);
      layer.scatterSpawnRateRandom =
          std::clamp(scatter.value("spawnRateRandom", 0.25), 0.0, 1.0);
      layer.scatterMaxSpawnCount =
          std::max(0, scatter.value("maxSpawnCount", 0));
      layer.scatterMaxConcurrent =
          std::max(1, scatter.value("maxConcurrent", 8));
      layer.scatterAvoidRepeat =
          scatter.value("avoidImmediateRepeat", true);
      layer.scatterCooldownSec =
          std::max(0.0, scatter.value("cooldownSec", 0.0));
      layer.scatterPanSpread =
          std::clamp(scatter.value("panSpread", 0.5), 0.0, 1.0);
      layer.scatterGainRandomDb =
          std::clamp(scatter.value("gainRandomDb", 0.0), 0.0, 24.0);
      layer.scatterPitchRandomSemitones =
          std::clamp(scatter.value("pitchRandomSemitones", 0.0), 0.0, 24.0);

      if (!scatter.contains("items") || !scatter["items"].is_array()) {
        continue;
      }
      for (const auto& item : scatter["items"]) {
        if (!item.is_object()) continue;
        const std::string relative = item.value("audio", "");
        if (relative.empty()) continue;

        DecodedAudio audio;
        if (!loadAudioRelative(bankPath, relative, audio, error)) return false;

        AudioVariation variation;
        variation.id = item.value("id", "");
        variation.name = item.value("name", variation.id);
        variation.group = item.value("group", "");
        variation.samples = std::move(audio.samples);
        variation.channels = audio.channels;
        variation.sampleRate = audio.sampleRate;
        variation.weight = item.value("weight", 1.0);
        if (!(variation.weight > 0)) variation.weight = 1.0;
        variation.gainDb =
            std::clamp(item.value("gainDb", 0.0), -96.0, 24.0);
        variation.muted = item.value("muted", false);
        variation.fadeInSec =
            std::clamp(item.value("fadeInSec", 0.0), 0.0, 60.0);
        variation.fadeOutSec =
            std::clamp(item.value("fadeOutSec", 0.0), 0.0, 60.0);
        variation.fadeInShape = item.value("fadeInShape", 1);
        variation.fadeOutShape = item.value("fadeOutShape", 1);
        layer.variations.push_back(std::move(variation));
      }
      if (layer.variations.empty()) continue;
      layer.channels = layer.variations.front().channels;
      layer.sampleRate = layer.variations.front().sampleRate;
    } else if (hasPlaylist) {
      const auto& playlist = layerJson["playlist"];
      layer.playlistMode = playlist.value("mode", "random");
      layer.avoidImmediateRepeat =
          playlist.value("avoidImmediateRepeat", true);
      layer.playlistSelector = playlist.value("selector", "");
      layer.playlistDefaultGroup = playlist.value("defaultGroup", "");

      if (!playlist.contains("items") || !playlist["items"].is_array()) {
        continue;
      }
      for (const auto& item : playlist["items"]) {
        if (!item.is_object()) continue;
        const std::string relative = item.value("audio", "");
        if (relative.empty()) continue;

        DecodedAudio audio;
        if (!loadAudioRelative(bankPath, relative, audio, error)) {
          return false;
        }

        AudioVariation variation;
        variation.id = item.value("id", "");
        variation.name = item.value("name", variation.id);
        variation.group = item.value("group", "");
        variation.samples = std::move(audio.samples);
        variation.channels = audio.channels;
        variation.sampleRate = audio.sampleRate;
        variation.weight = item.value("weight", 1.0);
        if (!(variation.weight > 0)) variation.weight = 1.0;
        variation.gainDb =
            std::clamp(item.value("gainDb", 0.0), -96.0, 24.0);
        variation.muted = item.value("muted", false);
        variation.fadeInSec =
            std::clamp(item.value("fadeInSec", 0.0), 0.0, 60.0);
        variation.fadeOutSec =
            std::clamp(item.value("fadeOutSec", 0.0), 0.0, 60.0);
        variation.fadeInShape = item.value("fadeInShape", 1);
        variation.fadeOutShape = item.value("fadeOutShape", 1);
        layer.variations.push_back(std::move(variation));
      }
      if (layer.variations.empty()) continue;

      // Gain/pan for the layer follows the pool's channel layout.
      layer.channels = layer.variations.front().channels;
      layer.sampleRate = layer.variations.front().sampleRate;
    } else {
      const std::string relative = layerJson.value("audio", "");
      if (relative.empty()) continue;

      DecodedAudio audio;
      if (!loadAudioRelative(bankPath, relative, audio, error)) return false;
      layer.samples = std::move(audio.samples);
      layer.channels = audio.channels;
      layer.sampleRate = audio.sampleRate;
      layer.fadeInSec =
          std::clamp(layerJson.value("fadeInSec", 0.0), 0.0, 60.0);
      layer.fadeOutSec =
          std::clamp(layerJson.value("fadeOutSec", 0.0), 0.0, 60.0);
      layer.fadeInShape = layerJson.value("fadeInShape", 1);
      layer.fadeOutShape = layerJson.value("fadeOutShape", 1);
    }

    const double gainDb = layerJson.value("gainDb", 0.0);
    const double gain = std::pow(10.0, gainDb / 20.0);
    const double pan =
        std::clamp(layerJson.value("pan", 0.0), -1.0, 1.0);
    layer.gainDb = gainDb;
    layer.pan = pan;
    if (layer.channels == 1) {
      const double angle = (pan + 1.0) * kPi * 0.25;
      layer.gainLeft = gain * std::cos(angle);
      layer.gainRight = gain * std::sin(angle);
    } else {
      layer.gainLeft = gain * (pan > 0.0 ? 1.0 - pan : 1.0);
      layer.gainRight = gain * (pan < 0.0 ? 1.0 + pan : 1.0);
    }

    bank->layers.push_back(std::move(layer));
  }

  if (bank->layers.empty()) {
    error = "the event has no audio layer";
    return false;
  }

  if (bank->segments.empty()) {
    Segment segment;
    segment.id = "all";
    segment.name = bank->name;
    segment.start = 0;
    segment.end = bank->duration();
    // Action events are one-shots; timeline beds without explicit segments loop.
    segment.loop = event->value("type", "") == "timeline";
    bank->segments.push_back(std::move(segment));
  }

  const double duration = bank->duration();
  for (auto& segment : bank->segments) {
    segment.start = std::clamp(segment.start, 0.0, duration);
    segment.end = std::clamp(segment.end, 0.0, duration);
    if (segment.end <= segment.start) segment.end = duration;
  }
  std::sort(bank->segments.begin(), bank->segments.end(),
            [](const Segment& left, const Segment& right) {
              return left.start < right.start;
            });

  if (bank->startSegmentId.empty()) bank->startSegmentId = bank->segments.front().id;
  if (bank->segmentIndex(bank->startSegmentId) < 0) {
    bank->startSegmentId = bank->segments.front().id;
  }

  out = std::move(bank);
  return true;
}

PreviewEngine::PreviewEngine()
    : selectors_(std::make_shared<SelectorMap>()) {}
PreviewEngine::~PreviewEngine() = default;

void PreviewEngine::prepare(double sampleRate, uint32_t maxBlockSize) {
  hostSampleRate_ = sampleRate > 0 ? sampleRate : 48000;
  maxBlockSize_ = maxBlockSize > 0 ? maxBlockSize : 512;

  const auto bank = bankSnapshot();
  if (bank != nullptr) {
    std::shared_ptr<BankRuntime> runtime;
    prepareRuntime(bank, providerRegistry_, hostSampleRate_, maxBlockSize_,
                   runtime);
    std::atomic_store_explicit(&runtime_, std::move(runtime),
                               std::memory_order_release);
    bankChanged_.store(true);
  }
}

void PreviewEngine::setProviderRegistry(ProviderRegistry* registry) {
  providerRegistry_ = registry;
}

bool PreviewEngine::loadBundle(const std::string& path, std::string& error) {
  return loadBundle(path, "", error);
}

bool PreviewEngine::loadBundle(const std::string& path,
                               const std::string& eventId,
                               std::string& error) {
  std::shared_ptr<BankAudio> bank;
  if (!loadBankAudio(path, bank, error, eventId)) return false;

  std::shared_ptr<BankRuntime> runtime;
  prepareRuntime(bank, providerRegistry_, hostSampleRate_, maxBlockSize_,
                 runtime);

  std::atomic_store_explicit(&runtime_, std::move(runtime),
                             std::memory_order_release);
  std::atomic_store_explicit(&bank_,
                             std::shared_ptr<const BankAudio>(bank),
                             std::memory_order_release);
  std::atomic_store_explicit(
      &selectors_, std::shared_ptr<const SelectorMap>(
                       std::make_shared<SelectorMap>()),
      std::memory_order_release);
  activeSegmentIndex_.store(bank->segmentIndex(bank->startSegmentId));
  bankChanged_.store(true);
  startRequested_.store(false);
  stopRequested_.store(false);
  jumpRequested_.store(false);
  playing_.store(false);
  return true;
}

void PreviewEngine::start() {
  pendingStartSegment_.store(-1);
  startRequested_.store(true);
}

void PreviewEngine::start(const std::string& segmentId) {
  const auto bank = bankSnapshot();
  const int segmentIndex = bank ? bank->segmentIndex(segmentId) : -1;
  pendingStartSegment_.store(segmentIndex);
  startRequested_.store(true);
}

void PreviewEngine::stop() {
  stopRequested_.store(true);
}

void PreviewEngine::jump(const std::string& segmentId) {
  const auto bank = bankSnapshot();
  if (!bank) return;
  const int segmentIndex = bank->segmentIndex(segmentId);
  if (segmentIndex < 0) return;
  pendingSegment_.store(segmentIndex);
  jumpRequested_.store(true);
}

std::shared_ptr<const BankAudio> PreviewEngine::bankSnapshot() const {
  return std::atomic_load_explicit(&bank_, std::memory_order_acquire);
}

std::shared_ptr<BankRuntime> PreviewEngine::runtimeSnapshot() const {
  return std::atomic_load_explicit(&runtime_, std::memory_order_acquire);
}

std::shared_ptr<const PreviewEngine::SelectorMap> PreviewEngine::selectorsSnapshot()
    const {
  return std::atomic_load_explicit(&selectors_, std::memory_order_acquire);
}

bool PreviewEngine::setSelector(const std::string& name, const std::string& value) {
  if (name.empty()) return false;
  const auto previous = selectorsSnapshot();
  auto next = std::make_shared<SelectorMap>(
      previous != nullptr ? *previous : SelectorMap{});
  if (value.empty()) {
    next->erase(name);
  } else {
    (*next)[name] = value;
  }
  std::atomic_store_explicit(
      &selectors_, std::shared_ptr<const SelectorMap>(std::move(next)),
      std::memory_order_release);
  return true;
}

bool PreviewEngine::setParameter(const std::string& name, float value) {
  if (!std::isfinite(value)) return false;
  const auto runtime = runtimeSnapshot();
  if (runtime == nullptr) return false;

  for (BankRuntime::ParameterRuntime& parameter : runtime->parameters) {
    if (parameter.binding == nullptr || parameter.binding->name != name) {
      continue;
    }
    const double clamped =
        std::clamp((double)value, parameter.binding->min, parameter.binding->max);
    if (parameter.binding->value != nullptr) {
      parameter.binding->value->store(static_cast<float>(clamped));
    }
    return parameter.supported;
  }
  return false;
}

bool PreviewEngine::applyLiveMix(const nlohmann::json& mix) {
  if (!mix.is_object()) return false;
  const auto bank = bankSnapshot();
  const auto runtime = runtimeSnapshot();
  if (bank == nullptr || runtime == nullptr) return false;

  if (mix.contains("eventId") && mix["eventId"].is_string()) {
    const std::string id = mix["eventId"].get<std::string>();
    // Ignore a live file left over from a different event.
    if (!id.empty() && !bank->eventId.empty() && id != bank->eventId) {
      return false;
    }
  }

  const auto readNumber = [](const nlohmann::json& object, const char* key,
                             double fallback) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_number()) return fallback;
    return found->get<double>();
  };

  if (mix.contains("eventGainDb")) {
    runtime->eventGainDb = readNumber(mix, "eventGainDb", runtime->eventGainDb);
  }
  if (mix.contains("eventPan")) {
    runtime->eventPan = std::clamp(
        readNumber(mix, "eventPan", runtime->eventPan), -1.0, 1.0);
  }

  if (mix.contains("groups") && mix["groups"].is_array()) {
    for (const auto& entry : mix["groups"]) {
      if (!entry.is_object()) continue;
      const auto id = entry.find("id");
      if (id == entry.end() || !id->is_string()) continue;
      for (std::size_t index = 0; index < bank->groups.size(); index += 1) {
        if (bank->groups[index].id != id->get<std::string>()) continue;
        runtime->groupGainDb[index] =
            readNumber(entry, "gainDb", runtime->groupGainDb[index]);
        runtime->groupPan[index] = std::clamp(
            readNumber(entry, "pan", runtime->groupPan[index]), -1.0, 1.0);
        break;
      }
    }
  }

  if (mix.contains("layers") && mix["layers"].is_array()) {
    for (const auto& entry : mix["layers"]) {
      if (!entry.is_object()) continue;
      const auto id = entry.find("id");
      if (id == entry.end() || !id->is_string()) continue;
      for (std::size_t index = 0; index < bank->layers.size(); index += 1) {
        if (bank->layers[index].id != id->get<std::string>()) continue;
        runtime->layerGainDb[index] =
            readNumber(entry, "gainDb", runtime->layerGainDb[index]);
        runtime->layerPan[index] = std::clamp(
            readNumber(entry, "pan", runtime->layerPan[index]), -1.0, 1.0);
        computeLayerGain(bank->layers[index], runtime->layerGainDb[index],
                         runtime->layerPan[index],
                         runtime->layerGainLeft[index],
                         runtime->layerGainRight[index]);
        if (entry.contains("items") && entry["items"].is_array() &&
            index < runtime->variationGainDb.size()) {
          auto& gains = runtime->variationGainDb[index];
          for (const auto& item : entry["items"]) {
            if (!item.is_object()) continue;
            const auto itemId = item.find("id");
            if (itemId == item.end() || !itemId->is_string()) continue;
            for (std::size_t variationIndex = 0;
                 variationIndex < bank->layers[index].variations.size();
                 variationIndex += 1) {
              if (bank->layers[index].variations[variationIndex].id !=
                  itemId->get<std::string>()) {
                continue;
              }
              if (variationIndex < gains.size()) {
                gains[variationIndex] = readNumber(
                    item, "gainDb", gains[variationIndex]);
              }
              break;
            }
          }
        }
        break;
      }
    }
  }

  return true;
}

void PreviewEngine::startRequestedVoice(int segmentIndex) {
  const auto bank = bankSnapshot();
  if (!bank || segmentIndex < 0 ||
      segmentIndex >= static_cast<int>(bank->segments.size())) {
    return;
  }

  voices_[0] = Voice{};
  voices_[1] = Voice{};
  voices_[0].active = true;
  voices_[0].segmentIndex = segmentIndex;
  voices_[0].position = bank->segments[static_cast<std::size_t>(segmentIndex)].start;
  activeVoice_ = 0;
  activeSegmentIndex_.store(segmentIndex);
  playing_.store(true);
  planScatterVoice(voices_[0], *bank, segmentIndex);

  const auto runtime = runtimeSnapshot();
  if (runtime != nullptr) {
    const auto selectors = selectorsSnapshot();
    selectVoiceVariations(bank, runtime, runtime->voiceSelections[0],
                          selectors.get());
    runtime->master.reset();
    for (GroupRuntime& group : runtime->groups) group.chain.reset();
  }
}

void PreviewEngine::startJump(int segmentIndex) {
  const auto bank = bankSnapshot();
  if (!bank || segmentIndex < 0 ||
      segmentIndex >= static_cast<int>(bank->segments.size())) {
    return;
  }
  if (activeVoice_ < 0 || !voices_[activeVoice_].active) {
    startRequestedVoice(segmentIndex);
    return;
  }

  const Segment& target = bank->segments[static_cast<std::size_t>(segmentIndex)];
  const double targetDuration = target.end - target.start;
  const double fade = std::max(
      0.0, std::min(bank->defaultCrossfadeSec, targetDuration));

  const int outgoingIndex = activeVoice_;
  const int incomingIndex = 1 - outgoingIndex;

  voices_[outgoingIndex].fadingIn = false;
  voices_[outgoingIndex].fadingOut = fade > 0.0;
  voices_[outgoingIndex].fadeElapsed = 0;
  voices_[outgoingIndex].fadeTotal = fade;

  Voice& incoming = voices_[incomingIndex];
  incoming = Voice{};
  incoming.active = true;
  incoming.segmentIndex = segmentIndex;
  incoming.position = target.start;
  incoming.fadingIn = fade > 0.0;
  incoming.fadeElapsed = 0;
  incoming.fadeTotal = fade;

  const auto runtime = runtimeSnapshot();
  if (runtime != nullptr) {
    const auto selectors = selectorsSnapshot();
    selectVoiceVariations(bank, runtime,
                          runtime->voiceSelections[incomingIndex],
                          selectors.get());
  }
  planScatterVoice(incoming, *bank, segmentIndex);

  activeVoice_ = incomingIndex;
  activeSegmentIndex_.store(segmentIndex);
  playing_.store(true);
}

void PreviewEngine::render(float** outputs, std::size_t frames) {
  for (std::size_t frame = 0; frame < frames; frame += 1) {
    outputs[0][frame] = 0.0f;
    if (outputs[1] != nullptr) outputs[1][frame] = 0.0f;
  }

  if (bankChanged_.exchange(false)) {
    voices_[0] = Voice{};
    voices_[1] = Voice{};
    activeVoice_ = -1;
    playing_.store(false);
    const auto changed = bankSnapshot();
    activeSegmentIndex_.store(
        changed ? changed->segmentIndex(changed->startSegmentId) : -1);
  }
  if (stopRequested_.exchange(false)) {
    voices_[0] = Voice{};
    voices_[1] = Voice{};
    activeVoice_ = -1;
    playing_.store(false);
  }
  if (startRequested_.exchange(false)) {
    const auto bank = bankSnapshot();
    if (bank) {
      int segmentIndex = pendingStartSegment_.exchange(-1);
      if (segmentIndex < 0) segmentIndex = bank->segmentIndex(bank->startSegmentId);

      const auto runtime = runtimeSnapshot();
      bool allowed = true;
      if (runtime != nullptr && bank->type == "action" &&
          bank->cooldownSec > 0 &&
          runtime->clock - runtime->lastEventStart < bank->cooldownSec) {
        allowed = false;
        runtime->lastTriggerRejected = true;
      }
      if (allowed) {
        startRequestedVoice(segmentIndex);
        if (runtime != nullptr && segmentIndex >= 0) {
          runtime->lastEventStart = runtime->clock;
          runtime->lastTriggerRejected = false;
        }
      }
    }
  }
  if (jumpRequested_.exchange(false)) {
    startJump(pendingSegment_.load());
  }

  const auto bank = bankSnapshot();
  if (!bank || frames == 0) {
    playing_.store(false);
    return;
  }

  if (bank->layers.empty()) {
    playing_.store(false);
    return;
  }

  frames = std::min(frames, static_cast<std::size_t>(maxBlockSize_));

  const double step = 1.0 / hostSampleRate_;
  bool anyActive = false;

  auto runtime = runtimeSnapshot();
  if (runtime != nullptr && runtime->bank != bank) runtime = nullptr;

  if (runtime != nullptr) {
    for (BankRuntime::ParameterRuntime& parameter : runtime->parameters) {
      if (!parameter.supported || parameter.binding == nullptr ||
          parameter.binding->value == nullptr) {
        continue;
      }
      const float current = parameter.binding->value->load();
      if (current == parameter.applied) continue;

      bool applied = false;
      switch (parameter.kind) {
        case BankRuntime::ParameterRuntime::Kind::FxProvider:
        case BankRuntime::ParameterRuntime::Kind::FxStandard: {
          FxChain* chain =
              parameter.master
                  ? &runtime->master
                  : (parameter.groupIndex >= 0 &&
                             parameter.groupIndex <
                                 (int)runtime->groups.size()
                         ? &runtime->groups[parameter.groupIndex].chain
                         : nullptr);
          if (chain != nullptr) {
            applied = parameter.kind ==
                              BankRuntime::ParameterRuntime::Kind::FxProvider
                          ? chain->setProviderParam(parameter.binding->fxId,
                                                    parameter.binding->providerParam,
                                                    current)
                          : chain->setStandardParam(parameter.binding->fxId,
                                                    parameter.property, current);
          }
          break;
        }
        case BankRuntime::ParameterRuntime::Kind::EventGain:
          runtime->eventGainDb = current;
          applied = true;
          break;
        case BankRuntime::ParameterRuntime::Kind::EventPan:
          runtime->eventPan = std::clamp((double)current, -1.0, 1.0);
          applied = true;
          break;
        case BankRuntime::ParameterRuntime::Kind::GroupGain:
          if (parameter.groupIndex >= 0 &&
              parameter.groupIndex < (int)runtime->groupGainDb.size()) {
            runtime->groupGainDb[parameter.groupIndex] = current;
            applied = true;
          }
          break;
        case BankRuntime::ParameterRuntime::Kind::GroupPan:
          if (parameter.groupIndex >= 0 &&
              parameter.groupIndex < (int)runtime->groupPan.size()) {
            runtime->groupPan[parameter.groupIndex] =
                std::clamp((double)current, -1.0, 1.0);
            applied = true;
          }
          break;
        case BankRuntime::ParameterRuntime::Kind::LayerGain:
          if (parameter.layerIndex >= 0 &&
              parameter.layerIndex < (int)runtime->layerGainDb.size()) {
            runtime->layerGainDb[parameter.layerIndex] = current;
            computeLayerGain(bank->layers[parameter.layerIndex],
                             runtime->layerGainDb[parameter.layerIndex],
                             runtime->layerPan[parameter.layerIndex],
                             runtime->layerGainLeft[parameter.layerIndex],
                             runtime->layerGainRight[parameter.layerIndex]);
            applied = true;
          }
          break;
        case BankRuntime::ParameterRuntime::Kind::LayerPan:
          if (parameter.layerIndex >= 0 &&
              parameter.layerIndex < (int)runtime->layerPan.size()) {
            runtime->layerPan[parameter.layerIndex] =
                std::clamp((double)current, -1.0, 1.0);
            computeLayerGain(bank->layers[parameter.layerIndex],
                             runtime->layerGainDb[parameter.layerIndex],
                             runtime->layerPan[parameter.layerIndex],
                             runtime->layerGainLeft[parameter.layerIndex],
                             runtime->layerGainRight[parameter.layerIndex]);
            applied = true;
          }
          break;
        default:
          break;
      }
      if (applied) parameter.applied = current;
    }
  }

  float* mixLeft = runtime != nullptr ? runtime->masterLeft.data() : outputs[0];
  float* mixRight = runtime != nullptr
                        ? runtime->masterRight.data()
                        : (outputs[1] != nullptr ? outputs[1] : nullptr);

  if (runtime != nullptr) {
    for (std::size_t frame = 0; frame < frames; frame += 1) {
      runtime->masterLeft[frame] = 0.0f;
      runtime->masterRight[frame] = 0.0f;
      for (GroupRuntime& group : runtime->groups) {
        group.left[frame] = 0.0f;
        group.right[frame] = 0.0f;
      }
    }
  }

  for (std::size_t voiceIndex = 0; voiceIndex < 2; voiceIndex += 1) {
    Voice& voice = voices_[voiceIndex];
    if (!voice.active || voice.segmentIndex < 0 ||
        voice.segmentIndex >= static_cast<int>(bank->segments.size())) {
      voice.active = false;
      continue;
    }
    anyActive = true;

    const std::vector<std::vector<int>>* selection =
        runtime != nullptr && voiceIndex < runtime->voiceSelections.size()
            ? &runtime->voiceSelections[voiceIndex]
            : nullptr;
    const Segment segment = bank->segments[static_cast<std::size_t>(voice.segmentIndex)];
    for (std::size_t frame = 0; frame < frames; frame += 1) {
      if (!voice.active || voice.position >= segment.end) {
        if (segment.loop && segment.end > segment.start) {
          voice.position = segment.start;
          voice.pass += 1;
          planScatterVoice(voice, *bank, voice.segmentIndex);
        } else {
          voice.active = false;
          break;
        }
      }

      double gain = 1.0;
      if (voice.fadeTotal > 0.0 && (voice.fadingIn || voice.fadingOut)) {
        const double progress =
            std::clamp(voice.fadeElapsed / voice.fadeTotal, 0.0, 1.0);
        gain = voice.fadingIn ? std::sin(progress * kPi * 0.5)
                              : std::cos(progress * kPi * 0.5);
      }

      for (std::size_t layerIndex = 0; layerIndex < bank->layers.size();
           layerIndex += 1) {
        const AudioLayer& layer = bank->layers[layerIndex];
        const double local = voice.position - layer.startTime;
        if (local < 0.0) continue;

        const double layerLeft =
            runtime != nullptr && layerIndex < runtime->layerGainLeft.size()
                ? runtime->layerGainLeft[layerIndex]
                : layer.gainLeft;
        const double layerRight =
            runtime != nullptr && layerIndex < runtime->layerGainRight.size()
                ? runtime->layerGainRight[layerIndex]
                : layer.gainRight;

        const auto mixSource = [&](const std::vector<float>& samples,
                                   int channels, int sampleRate,
                                   double sourceDuration, double sourceGain,
                                   double fadeInSec, double fadeOutSec,
                                   int fadeInShape, int fadeOutShape) {
          if (channels <= 0 || sampleRate <= 0 || local >= sourceDuration) {
            return;
          }
          const int totalFrames = static_cast<int>(
              samples.size() / static_cast<std::size_t>(channels));
          if (totalFrames <= 0) return;

          const double fade = itemFadeGain(local, sourceDuration, fadeInSec,
                                           fadeOutSec, fadeInShape,
                                           fadeOutShape);
          const double sourcePosition = local * sampleRate;
          const auto frame0 =
              static_cast<std::size_t>(std::max(0.0, sourcePosition));
          if (frame0 >= static_cast<std::size_t>(totalFrames)) return;
          const auto frame1 =
              std::min(frame0 + 1, static_cast<std::size_t>(totalFrames - 1));
          const float fraction = static_cast<float>(sourcePosition - frame0);

          float leftSample = 0;
          float rightSample = 0;
          if (channels == 1) {
            const float sample = samples[frame0] * (1.0f - fraction) +
                                 samples[frame1] * fraction;
            leftSample = static_cast<float>(layerLeft * sourceGain * fade * sample);
            rightSample = static_cast<float>(layerRight * sourceGain * fade * sample);
          } else {
            const std::size_t index0 = frame0 * 2;
            const std::size_t index1 = frame1 * 2;
            const float sourceLeft =
                samples[index0] * (1.0f - fraction) +
                samples[index1] * fraction;
            const float sourceRight =
                samples[index0 + 1] * (1.0f - fraction) +
                samples[index1 + 1] * fraction;
            leftSample =
                static_cast<float>(layerLeft * sourceGain * fade * sourceLeft);
            rightSample =
                static_cast<float>(layerRight * sourceGain * fade * sourceRight);
          }

          if (runtime != nullptr && layer.groupIndex >= 0 &&
              layer.groupIndex < static_cast<int>(runtime->groups.size())) {
            GroupRuntime& group =
                runtime->groups[static_cast<std::size_t>(layer.groupIndex)];
            group.left[frame] += static_cast<float>(gain * leftSample);
            group.right[frame] += static_cast<float>(gain * rightSample);
          } else {
            mixLeft[frame] += static_cast<float>(gain * leftSample);
            if (mixRight != nullptr) {
              mixRight[frame] += static_cast<float>(gain * rightSample);
            }
          }
        };

        if (layer.scatter) {
          if (layerIndex >= voice.scatter.size()) continue;
          const double baseGainDb =
              runtime != nullptr && layerIndex < runtime->layerGainDb.size()
                  ? runtime->layerGainDb[layerIndex]
                  : layer.gainDb;
          const double basePan =
              runtime != nullptr && layerIndex < runtime->layerPan.size()
                  ? runtime->layerPan[layerIndex]
                  : layer.pan;
          for (const ScatterSpawn& spawn : voice.scatter[layerIndex]) {
            if (spawn.variation < 0 ||
                spawn.variation >=
                    static_cast<int>(layer.variations.size())) {
              continue;
            }
            const AudioVariation& variation =
                layer.variations[static_cast<std::size_t>(spawn.variation)];
            if (variation.muted) continue;
            const double elapsed = voice.position - spawn.at;
            if (elapsed < 0.0 || elapsed >= variation.duration()) continue;

            const int totalFrames = static_cast<int>(
                variation.samples.size() /
                static_cast<std::size_t>(std::max(1, variation.channels)));
            if (totalFrames <= 0) continue;
            const double pitchRate =
                std::pow(2.0, spawn.pitchSemitones / 12.0);
            const double sourcePosition =
                elapsed * pitchRate * variation.sampleRate;
            const auto frame0 =
                static_cast<std::size_t>(std::max(0.0, sourcePosition));
            if (frame0 >= static_cast<std::size_t>(totalFrames)) continue;
            const auto frame1 = std::min(
                frame0 + 1, static_cast<std::size_t>(totalFrames - 1));
            const float fraction =
                static_cast<float>(sourcePosition - frame0);

            const double pan =
                std::clamp(basePan + spawn.pan, -1.0, 1.0);
            const double fade = itemFadeGain(
                elapsed, variation.duration(), variation.fadeInSec,
                variation.fadeOutSec, variation.fadeInShape,
                variation.fadeOutShape);
            const double sampleGain = fade * std::pow(
                10.0,
                (baseGainDb +
                 variationGainValue(runtime.get(), layerIndex,
                                    static_cast<std::size_t>(spawn.variation),
                                    variation.gainDb) +
                 spawn.gainDb) /
                    20.0);
            double leftGain = sampleGain;
            double rightGain = sampleGain;
            if (variation.channels == 1) {
              const double angle = (pan + 1.0) * kPi * 0.25;
              leftGain = sampleGain * std::cos(angle);
              rightGain = sampleGain * std::sin(angle);
            } else {
              leftGain = sampleGain * (pan > 0.0 ? 1.0 - pan : 1.0);
              rightGain = sampleGain * (pan < 0.0 ? 1.0 + pan : 1.0);
            }

            float leftSample = 0;
            float rightSample = 0;
            if (variation.channels == 1) {
              const float sample =
                  variation.samples[frame0] * (1.0f - fraction) +
                  variation.samples[frame1] * fraction;
              leftSample = static_cast<float>(leftGain * sample);
              rightSample = static_cast<float>(rightGain * sample);
            } else {
              const std::size_t index0 = frame0 * 2;
              const std::size_t index1 = frame1 * 2;
              const float sourceLeft =
                  variation.samples[index0] * (1.0f - fraction) +
                  variation.samples[index1] * fraction;
              const float sourceRight =
                  variation.samples[index0 + 1] * (1.0f - fraction) +
                  variation.samples[index1 + 1] * fraction;
              leftSample = static_cast<float>(leftGain * sourceLeft);
              rightSample = static_cast<float>(rightGain * sourceRight);
            }

            if (runtime != nullptr && layer.groupIndex >= 0 &&
                layer.groupIndex <
                    static_cast<int>(runtime->groups.size())) {
              GroupRuntime& group =
                  runtime->groups[static_cast<std::size_t>(layer.groupIndex)];
              group.left[frame] += static_cast<float>(gain * leftSample);
              group.right[frame] += static_cast<float>(gain * rightSample);
            } else {
              mixLeft[frame] += static_cast<float>(gain * leftSample);
              if (mixRight != nullptr) {
                mixRight[frame] += static_cast<float>(gain * rightSample);
              }
            }
          }
        } else if (layer.variations.empty()) {
          mixSource(layer.samples, layer.channels, layer.sampleRate,
                    layer.duration(), 1.0, layer.fadeInSec, layer.fadeOutSec,
                    layer.fadeInShape, layer.fadeOutShape);
        } else {
          if (selection == nullptr || layerIndex >= selection->size()) {
            continue;
          }
          for (const int selected : (*selection)[layerIndex]) {
            if (selected < 0 ||
                selected >= static_cast<int>(layer.variations.size())) {
              continue;
            }
            const AudioVariation& variation =
                layer.variations[static_cast<std::size_t>(selected)];
            if (variation.muted) continue;
            mixSource(variation.samples, variation.channels,
                      variation.sampleRate, variation.duration(),
                      std::pow(10.0,
                               variationGainValue(runtime.get(), layerIndex,
                                                  static_cast<std::size_t>(selected),
                                                  variation.gainDb) /
                                   20.0),
                      variation.fadeInSec, variation.fadeOutSec,
                      variation.fadeInShape, variation.fadeOutShape);
          }
        }
      }

      voice.position += step;
      if (voice.fadeTotal > 0.0 && (voice.fadingIn || voice.fadingOut)) {
        voice.fadeElapsed += step;
        if (voice.fadeElapsed >= voice.fadeTotal) {
          if (voice.fadingOut) {
            voice.active = false;
            break;
          }
          voice.fadingIn = false;
        }
      }
    }
  }

  if (runtime != nullptr) {
    runtime->clock +=
        static_cast<double>(frames) / static_cast<double>(hostSampleRate_);
    for (std::size_t groupIndex = 0; groupIndex < runtime->groups.size();
         groupIndex += 1) {
      GroupRuntime& group = runtime->groups[groupIndex];
      if (group.definition == nullptr) continue;
      const double gainDb = groupIndex < runtime->groupGainDb.size()
                                ? runtime->groupGainDb[groupIndex]
                                : group.definition->gainDb;
      const double pan = groupIndex < runtime->groupPan.size()
                             ? runtime->groupPan[groupIndex]
                             : group.definition->pan;
      const double gain = std::pow(10.0, gainDb / 20.0);
      const double clampedPan = std::clamp(pan, -1.0, 1.0);
      const double leftGain =
          gain * (clampedPan > 0.0 ? 1.0 - clampedPan : 1.0);
      const double rightGain =
          gain * (clampedPan < 0.0 ? 1.0 + clampedPan : 1.0);
      group.chain.process(group.left.data(), group.right.data(),
                          static_cast<uint32_t>(frames));
      for (std::size_t frame = 0; frame < frames; frame += 1) {
        group.left[frame] = static_cast<float>(group.left[frame] * leftGain);
        group.right[frame] = static_cast<float>(group.right[frame] * rightGain);
        runtime->masterLeft[frame] += group.left[frame];
        runtime->masterRight[frame] += group.right[frame];
      }
    }

    runtime->master.process(runtime->masterLeft.data(),
                            runtime->masterRight.data(),
                            static_cast<uint32_t>(frames));
    const double eventGain = std::pow(10.0, runtime->eventGainDb / 20.0);
    const double eventPanValue = std::clamp(runtime->eventPan, -1.0, 1.0);
    const double eventLeft =
        eventGain * (eventPanValue > 0.0 ? 1.0 - eventPanValue : 1.0);
    const double eventRight =
        eventGain * (eventPanValue < 0.0 ? 1.0 + eventPanValue : 1.0);
    for (std::size_t frame = 0; frame < frames; frame += 1) {
      outputs[0][frame] = static_cast<float>(runtime->masterLeft[frame] * eventLeft);
      if (outputs[1] != nullptr) {
        outputs[1][frame] =
            static_cast<float>(runtime->masterRight[frame] * eventRight);
      }
    }
  }

  if (!anyActive) playing_.store(false);
}

nlohmann::json PreviewEngine::statusJson() const {
  const auto bank = bankSnapshot();
  nlohmann::json status;
  status["loaded"] = bank != nullptr;
  status["playing"] = playing_.load();
  if (!bank) return status;

  status["event"] = bank->name;
  status["eventType"] = bank->type;
  status["bundle"] = bank->bundlePath;
  status["defaultCrossfadeSec"] = bank->defaultCrossfadeSec;
  status["eventCooldownSec"] = bank->cooldownSec;
  status["cooldownRemaining"] = 0.0;
  status["triggerRejected"] = false;
  status["activeSegment"] = "";
  const int activeIndex = activeSegmentIndex_.load();
  if (activeIndex >= 0 &&
      activeIndex < static_cast<int>(bank->segments.size())) {
    status["activeSegment"] = bank->segments[static_cast<std::size_t>(activeIndex)].id;
  }

  status["segments"] = nlohmann::json::array();
  for (const auto& segment : bank->segments) {
    status["segments"].push_back(
        {{"id", segment.id},
         {"name", segment.name},
         {"start", segment.start},
         {"end", segment.end},
         {"loop", segment.loop}});
  }

  status["parameters"] = nlohmann::json::array();
  status["fxErrors"] = nlohmann::json::array();
  status["variations"] = nlohmann::json::array();
  status["selectors"] = nlohmann::json::array();
  const auto selectors = selectorsSnapshot();
  {
    std::map<std::string, std::set<std::string>> groupsByName;
    std::map<std::string, std::string> defaultByName;
    for (const AudioLayer& layer : bank->layers) {
      if (layer.playlistSelector.empty()) continue;
      auto& groups = groupsByName[layer.playlistSelector];
      for (const AudioVariation& variation : layer.variations) {
        if (!variation.group.empty()) groups.insert(variation.group);
      }
      if (!layer.playlistDefaultGroup.empty() &&
          defaultByName.find(layer.playlistSelector) ==
              defaultByName.end()) {
        defaultByName[layer.playlistSelector] = layer.playlistDefaultGroup;
      }
    }
    for (const auto& entry : groupsByName) {
      std::string selected;
      if (selectors != nullptr) {
        const auto found = selectors->find(entry.first);
        if (found != selectors->end()) selected = found->second;
      }
      if (selected.empty()) {
        const auto fallback = defaultByName.find(entry.first);
        if (fallback != defaultByName.end()) selected = fallback->second;
      }
      nlohmann::json groups = nlohmann::json::array();
      for (const std::string& group : entry.second) groups.push_back(group);
      nlohmann::json selector = {
          {"name", entry.first},
          {"groups", std::move(groups)},
          {"defaultGroup",
           defaultByName.find(entry.first) == defaultByName.end()
               ? std::string()
               : defaultByName[entry.first]},
          {"selected", selected}};
      status["selectors"].push_back(std::move(selector));
    }
  }
  const auto runtime = runtimeSnapshot();
  if (runtime != nullptr) {
    status["cooldownRemaining"] =
        bank->cooldownSec > 0
            ? std::max(0.0, bank->cooldownSec -
                                (runtime->clock - runtime->lastEventStart))
            : 0.0;
    status["triggerRejected"] = runtime->lastTriggerRejected;
    for (const BankRuntime::ParameterRuntime& parameter : runtime->parameters) {
      if (parameter.binding == nullptr) continue;
      const float value = parameter.binding->value != nullptr
                              ? parameter.binding->value->load()
                              : (float)parameter.binding->defaultValue;
      status["parameters"].push_back(
          {{"id", parameter.binding->id},
           {"name", parameter.binding->name},
           {"label", parameter.binding->label},
           {"value", value},
           {"min", parameter.binding->min},
           {"max", parameter.binding->max},
           {"target", parameter.targetLabel},
           {"provider",
            parameter.kind ==
                BankRuntime::ParameterRuntime::Kind::FxProvider},
           {"supported", parameter.supported}});
    }
    for (const std::string& error : runtime->errors) {
      status["fxErrors"].push_back(error);
    }

    const int voiceIndex = activeVoice_;
    const std::vector<std::vector<int>>* selection =
        voiceIndex >= 0 && voiceIndex < 2
            ? &runtime->voiceSelections[static_cast<std::size_t>(voiceIndex)]
            : nullptr;
    for (std::size_t index = 0; index < bank->layers.size(); index += 1) {
      const AudioLayer& layer = bank->layers[index];
      if (layer.variations.empty()) {
        // A single-file audio layer (a bed) has no pool, but it is still an
        // audible source the player should list while it runs.
        if (layer.samples.empty()) continue;
        const bool audioPlaying =
            voiceIndex >= 0 && voiceIndex < 2 && voices_[voiceIndex].active &&
            voices_[voiceIndex].position >= layer.startTime &&
            voices_[voiceIndex].position < layer.startTime + layer.duration();
        nlohmann::json entry = {
            {"layer", layer.name},
            {"id", layer.id},
            {"mode", "audio"},
            {"playing", audioPlaying},
            {"items", nlohmann::json::array()},
        };
        if (audioPlaying) {
          entry["items"].push_back(
              {{"id", layer.id}, {"name", layer.name}});
        }
        status["variations"].push_back(std::move(entry));
        continue;
      }

      nlohmann::json entry = {
          {"layer", layer.name},
          {"id", layer.id},
          {"mode", layer.scatter ? "scatter" : layer.playlistMode},
      };
      bool entryPlaying = status["playing"].get<bool>();
      entry["items"] = nlohmann::json::array();
      const auto append = [&entry](const AudioVariation& variation) {
        entry["items"].push_back(
            {{"id", variation.id},
             {"name",
              variation.name.empty() ? variation.id : variation.name}});
      };

      if (layer.scatter) {
        if (voiceIndex >= 0 && voiceIndex < 2 &&
            index < voices_[voiceIndex].scatter.size()) {
          const auto& voice = voices_[voiceIndex];
          const auto& spawns = voice.scatter[index];
          // Scatter overlaps by design, so report every pool item that is still
          // audible at the current position, not only the most recent spawn.
          std::vector<int> active;
          for (const ScatterSpawn& spawn : spawns) {
            if (spawn.at > voice.position) break;
            if (spawn.variation < 0 ||
                spawn.variation >= static_cast<int>(layer.variations.size())) {
              continue;
            }
            const AudioVariation& variation =
                layer.variations[static_cast<std::size_t>(spawn.variation)];
            if (variation.muted) continue;
            const double pitchRate =
                std::pow(2.0, spawn.pitchSemitones / 12.0);
            const double audible = variation.duration() / pitchRate;
            if (voice.position - spawn.at >= audible) continue;
            if (std::find(active.begin(), active.end(), spawn.variation) ==
                active.end()) {
              active.push_back(spawn.variation);
            }
          }
          for (const int variationIndex : active) {
            append(layer.variations[static_cast<std::size_t>(variationIndex)]);
          }
          // A scatter layer can be between spawns even while the event plays.
          entryPlaying = entryPlaying && !active.empty();
        }
      } else if (selection != nullptr && index < selection->size()) {
        for (const int selected : (*selection)[index]) {
          if (selected >= 0 &&
              selected < static_cast<int>(layer.variations.size())) {
            append(layer.variations[static_cast<std::size_t>(selected)]);
          }
        }
      }
      entry["playing"] = entryPlaying;
      status["variations"].push_back(std::move(entry));
    }
  }
  return status;
}

}  // namespace sprout::preview

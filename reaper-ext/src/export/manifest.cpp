#include "export/manifest.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include "metadata/metadata.h"
#include "export/manifest_json.h"
#include "providers/provider_catalog.h"

namespace sprout::exporting {
namespace {

struct Requirements {
  std::set<std::string> standardFx;
  std::set<std::string> providers;
};

void gatherRequirements(const layout::LayoutBank& bank, Requirements& requirements) {
  const auto gatherEvent = [&requirements](const layout::LayoutEvent& event) {
    for (const auto& processor : event.fx) {
      requirements.standardFx.insert(processor.type);
    }
    for (const auto& processor : event.extFx) {
      if (!processor.provider.empty()) {
        requirements.providers.insert(processor.provider);
      }
    }
    for (const auto& group : event.groups) {
      for (const auto& processor : group.fx) {
        requirements.standardFx.insert(processor.type);
      }
      for (const auto& processor : group.extFx) {
        if (!processor.provider.empty()) {
          requirements.providers.insert(processor.provider);
        }
      }
    }
  };
  for (const auto& event : bank.events) gatherEvent(event);
}

bool validateRequirements(
    const Requirements& requirements,
    const std::vector<std::pair<std::string, ProviderRequirement>>& resolved,
    const providers::Capabilities& capabilities,
    const std::string& targetPath, std::string& error) {
  std::vector<std::string> missing;
  const auto hasCodec = [&capabilities](const std::string& codec) {
    return std::find(capabilities.codecs.begin(), capabilities.codecs.end(),
                     codec) != capabilities.codecs.end();
  };
  if (!hasCodec("wav")) missing.push_back("codec \"wav\"");

  for (const auto& type : requirements.standardFx) {
    if (std::find(capabilities.standardFx.begin(),
                  capabilities.standardFx.end(),
                  type) == capabilities.standardFx.end()) {
      missing.push_back("standard FX \"" + type + "\"");
    }
  }
  for (const auto& requirement : resolved) {
    const providers::CapabilityProvider* match = nullptr;
    for (const auto& provider : capabilities.providers) {
      if (provider.id == requirement.first) {
        match = &provider;
        break;
      }
    }
    if (match == nullptr) {
      missing.push_back("provider \"" + requirement.first + "\"");
    } else if (match->version != requirement.second.version ||
               match->hash != requirement.second.hash) {
      missing.push_back("provider \"" + requirement.first + "\" " +
                        requirement.second.version + " " +
                        requirement.second.hash);
    }
  }

  if (missing.empty()) return true;
  std::string message = "target capabilities \"" + targetPath + "\" are missing ";
  for (std::size_t index = 0; index < missing.size(); index += 1) {
    if (index > 0) message += ", ";
    message += missing[index];
  }
  error = message;
  return false;
}

bool writeRequirements(const layout::LayoutBank& bank,
                       const std::filesystem::path& bankDirectory,
                       const ManifestOptions& options, Requirements& requirements,
                       std::string& error) {
  std::vector<std::pair<std::string, ProviderRequirement>> resolved;
  std::vector<std::string> unresolved;
  for (const auto& id : requirements.providers) {
    ProviderRequirement requirement;
    if (options.providers != nullptr) {
      const auto entry = options.providers->find(id);
      if (entry != options.providers->end()) requirement = entry->second;
    }
    if (requirement.version.empty() || requirement.hash.empty()) {
      unresolved.push_back(id);
      if (options.warnings != nullptr) {
        options.warnings->push_back("provider \"" + id +
                                    "\" is not installed; requirements.json "
                                    "records it unresolved");
      }
      continue;
    }
    resolved.emplace_back(id, requirement);
  }

  if (!options.targetCapabilitiesPath.empty()) {
    if (!unresolved.empty()) {
      std::string message =
          "target capabilities \"" + options.targetCapabilitiesPath +
          "\" cannot be validated; not installed: ";
      for (std::size_t index = 0; index < unresolved.size(); index += 1) {
        if (index > 0) message += ", ";
        message += "provider \"" + unresolved[index] + "\"";
      }
      error = message;
      return false;
    }
    providers::Capabilities capabilities;
    std::string capabilitiesError;
    if (!providers::loadCapabilitiesFile(options.targetCapabilitiesPath,
                                        capabilities, capabilitiesError)) {
      error = "could not read target capabilities: " + capabilitiesError;
      return false;
    }
    if (!validateRequirements(requirements, resolved, capabilities,
                              options.targetCapabilitiesPath, error)) {
      return false;
    }
  }

  std::ostringstream json;
  json << "{\n";
  json << "  \"schemaVersion\": \"2.1.0\",\n";
  json << "  \"bankId\": " << jsonString(bank.id) << ",\n";
  json << "  \"codecs\": [\"wav\"],\n";
  json << "  \"standardFx\": [";
  bool first = true;
  for (const auto& type : requirements.standardFx) {
    if (!first) json << ", ";
    first = false;
    json << jsonString(type);
  }
  json << "],\n";
  json << "  \"providers\": [\n";
  for (std::size_t index = 0; index < resolved.size(); index += 1) {
    json << "    {\n";
    json << "      \"id\": " << jsonString(resolved[index].first) << ",\n";
    json << "      \"version\": " << jsonString(resolved[index].second.version)
         << ",\n";
    json << "      \"hash\": " << jsonString(resolved[index].second.hash) << "\n";
    json << "    }";
    if (index + 1 < resolved.size()) json << ',';
    json << "\n";
  }
  json << "  ],\n";
  json << "  \"unresolvedProviders\": [";
  for (std::size_t index = 0; index < unresolved.size(); index += 1) {
    if (index > 0) json << ", ";
    json << jsonString(unresolved[index]);
  }
  json << "]\n}\n";

  std::ofstream stream(bankDirectory / "requirements.json", std::ios::trunc);
  if (!stream) {
    error = "could not write " + (bankDirectory / "requirements.json").string();
    return false;
  }
  stream << json.str();
  if (!stream) {
    error = "failed while writing " +
            (bankDirectory / "requirements.json").string();
    return false;
  }
  return true;
}

std::vector<const layout::LayoutLayer*> allLayers(const layout::LayoutEvent& event) {
  std::vector<const layout::LayoutLayer*> layers;
  for (const auto& layer : event.layers) layers.push_back(&layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) layers.push_back(&layer);
  }
  return layers;
}

double eventDuration(const layout::LayoutEvent& event,
                     const std::vector<const layout::LayoutLayer*>& layers) {
  (void)layers;
  double duration = 0;
  for (const auto& segment : event.segments) {
    duration = std::max(duration, segment.end);
  }
  return duration;
}

/** End of the audible content, used as the scatter span for action events. */
double eventContentEnd(const layout::LayoutEvent& event) {
  double end = 0;
  const auto visit = [&end](const layout::LayoutLayer& layer) {
    for (const auto& variation : layer.variations) {
      const double length =
          variation.length > 0 ? variation.length : variation.sourceLength;
      end = std::max(end, variation.position + length);
    }
  };
  for (const auto& layer : event.layers) visit(layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) visit(layer);
  }
  return end;
}

}  // namespace

std::string variationKey(const std::string& eventSlug, const std::string& layerSlug,
                         const std::string& variationSlug) {
  return eventSlug + "__" + layerSlug + "__" + variationSlug;
}

bool writeBankManifest(const layout::LayoutBank& bank,
                       const std::filesystem::path& bankDirectory,
                       const std::map<std::string, std::string>& variationAudio,
                       std::string& error, const ManifestOptions& options) {
  error.clear();
  if (bank.id.empty() || bank.id == "(no id)") {
    error = "bank \"" + bank.name + "\" has no stable id";
    return false;
  }
  if (bank.name.empty()) {
    error = "bank folder has no name";
    return false;
  }
  if (bank.events.empty()) {
    error = "bank \"" + bank.name + "\" has no events";
    return false;
  }

  std::ostringstream json;
  json << "{\n";
  json << "  \"schemaVersion\": \"2.1.0\",\n";
  json << "  \"bankId\": " << jsonString(bank.id) << ",\n";
  json << "  \"name\": " << jsonString(bank.name) << ",\n";
  const std::vector<metadata::ParameterSpec> bankParameterList =
      bankParameterSpecs(bank);
  if (!bankParameterList.empty()) {
    json << "  \"parameters\": ";
    writeParameterArray(json, bankParameterList, "  ");
    json << ",\n";
  }
  json << "  \"events\": [\n";

  for (std::size_t eventIndex = 0; eventIndex < bank.events.size(); eventIndex += 1) {
    const auto& event = bank.events[eventIndex];
    const auto layers = allLayers(event);
    if (layers.empty()) {
      error = "event \"" + event.name + "\" has no layers";
      return false;
    }
    if (event.type != "action" && event.type != "timeline") {
      error = "event \"" + event.name + "\" has unsupported type \"" + event.type + "\"";
      return false;
    }

    const double duration = eventDuration(event, layers);
    if (event.type == "timeline") {
      if (event.segments.empty()) {
        error = "timeline event \"" + event.name + "\" has no segments";
        return false;
      }
      if (event.startSegmentId.empty()) {
        error = "timeline event \"" + event.name + "\" has no start segment";
        return false;
      }
      if (duration <= 0) {
        error = "timeline event \"" + event.name + "\" has no duration";
        return false;
      }
    }

    // Scatter layers need a finite span: the event duration for a timeline, the
    // content end for an action (matching preview, EXP-23).
    const double span =
        event.type == "timeline" ? duration : eventContentEnd(event);

    std::vector<metadata::ParameterSpec> parameterSpecs;
    if (!collectEventParameters(event, parameterSpecs, error)) return false;

    // Bank FX exist for runtime control. A processor with no parameter target
    // should be a baked REAPER FX instead (EXP-38).
    std::set<std::string> parameterTargets;
    for (const auto& parameter : parameterSpecs) {
      if (parameter.hasTarget && parameter.target.scope == "fx" &&
          !parameter.target.fxId.empty()) {
        parameterTargets.insert(parameter.target.fxId);
      }
    }
    const auto warnUnparameterized =
        [&](const std::string& owner, const std::string& kind,
            const std::string& id, const std::string& label) {
          if (options.warnings == nullptr) return;
          if (parameterTargets.find(id) != parameterTargets.end()) return;
          options.warnings->push_back(
              owner + ": " + kind + " FX \"" + id + "\" (" + label +
              ") has no runtime parameter; fixed FX should be baked or exposed "
              "(EXP-38)");
        };
    for (const auto& processor : event.fx) {
      warnUnparameterized("event \"" + event.name + "\"", "standard",
                          processor.id, processor.type);
    }
    for (const auto& processor : event.extFx) {
      warnUnparameterized("event \"" + event.name + "\"", "provider",
                          processor.id, processor.provider);
    }
    for (const auto& group : event.groups) {
      for (const auto& processor : group.fx) {
        warnUnparameterized("group \"" + group.name + "\"", "standard",
                            processor.id, processor.type);
      }
      for (const auto& processor : group.extFx) {
        warnUnparameterized("group \"" + group.name + "\"", "provider",
                            processor.id, processor.provider);
      }
    }

    std::ostringstream groupJson;
    std::ostringstream layerJson;
    bool firstLayer = true;

    const auto appendLayer = [&](const layout::LayoutLayer& layer,
                                 const std::string& groupId) -> bool {
      if (layer.id.empty() || layer.id == "(no id)") {
        error = "layer \"" + layer.name + "\" has no stable id";
        return false;
      }
      if (layer.variations.empty()) {
        error = "layer \"" + layer.name + "\" has no audio";
        return false;
      }
      if (layer.mode == "scatter" && layer.scatterRate <= 0) {
        error = "scatter layer \"" + layer.name +
                "\" needs a spawn rate greater than zero";
        return false;
      }

      if (!firstLayer) layerJson << ",\n";
      firstLayer = false;

      layerJson << "      {\n";
      layerJson << "        \"id\": " << jsonString(layer.id) << ",\n";
      layerJson << "        \"name\": " << jsonString(layer.name) << ",\n";
      layerJson << "        \"startTime\": 0,\n";
      if (!groupId.empty()) {
        layerJson << "        \"groupId\": " << jsonString(groupId) << ",\n";
      }
      if (layer.mode == "scatter") {
        layerJson << "        \"duration\": " << number(span) << ",\n";
      }
      if (layer.gainDb != 0) {
        layerJson << "        \"gainDb\": " << number(layer.gainDb) << ",\n";
      }
      if (layer.pan != 0) {
        layerJson << "        \"pan\": " << number(layer.pan) << ",\n";
      }

      const auto audioFor = [&](const layout::LayoutVariation& variation,
                                std::string& path) -> bool {
        const std::string key = variationKey(event.slug, layer.slug, variation.slug);
        const auto entry = variationAudio.find(key);
        if (entry == variationAudio.end() || entry->second.empty()) {
          error = "no staged audio for variation \"" + variation.name + "\"";
          return false;
        }
        path = entry->second;
        return true;
      };

      const auto writeItems = [&](const char* indent) -> bool {
        for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
          const auto& variation = layer.variations[index];
          std::string path;
          if (!audioFor(variation, path)) return false;
          layerJson << indent << "  {\n";
          layerJson << indent << "    \"id\": " << jsonString(variation.id) << ",\n";
          layerJson << indent << "    \"audio\": " << jsonString(path) << ",\n";
          if (!variation.group.empty()) {
            layerJson << indent << "    \"group\": "
                      << jsonString(variation.group) << ",\n";
          }
          layerJson << indent << "    \"weight\": " << number(variation.weight);
          layerJson << "\n" << indent << "  }";
          if (index + 1 < layer.variations.size()) layerJson << ',';
          layerJson << "\n";
        }
        return true;
      };

      if (layer.mode == "audio") {
        std::string path;
        if (!audioFor(layer.variations.front(), path)) return false;
        layerJson << "        \"audio\": " << jsonString(path) << "\n";
      } else if (layer.mode == "playlist") {
        layerJson << "        \"playlist\": {\n";
        layerJson << "          \"mode\": " << jsonString(layer.playlistMode) << ",\n";
        layerJson << "          \"avoidImmediateRepeat\": "
                  << (layer.avoidImmediateRepeat ? "true" : "false");
        if (!layer.playlistSelector.empty()) {
          layerJson << ",\n          \"selector\": "
                    << jsonString(layer.playlistSelector);
        }
        if (!layer.playlistDefaultGroup.empty()) {
          layerJson << ",\n          \"defaultGroup\": "
                    << jsonString(layer.playlistDefaultGroup);
        }
        layerJson << ",\n          \"items\": [\n";
        if (!writeItems("            ")) return false;
        layerJson << "          ]\n        }\n";
      } else if (layer.mode == "scatter") {
        if (span <= 0) {
          error = "scatter layer \"" + layer.name +
                  "\" has no span; give the event a duration or content";
          return false;
        }
        layerJson << "        \"scatter\": {\n";
        layerJson << "          \"spawnRate\": " << number(layer.scatterRate) << ",\n";
        layerJson << "          \"spawnRateRandom\": "
                  << number(layer.scatterRateRandom) << ",\n";
        layerJson << "          \"maxSpawnCount\": " << layer.scatterMaxCount << ",\n";
        layerJson << "          \"maxConcurrent\": " << layer.scatterMaxConcurrent
                  << ",\n";
        layerJson << "          \"avoidImmediateRepeat\": "
                  << (layer.scatterAvoidRepeat ? "true" : "false") << ",\n";
        if (layer.scatterCooldownSec > 0) {
          layerJson << "          \"cooldownSec\": "
                    << number(layer.scatterCooldownSec) << ",\n";
        }
        layerJson << "          \"panSpread\": " << number(layer.scatterPanSpread)
                  << ",\n";
        if (layer.scatterGainRandomDb > 0) {
          layerJson << "          \"gainRandomDb\": "
                    << number(layer.scatterGainRandomDb) << ",\n";
        }
        if (layer.scatterPitchRandomSemitones > 0) {
          layerJson << "          \"pitchRandomSemitones\": "
                    << number(layer.scatterPitchRandomSemitones) << ",\n";
        }
        layerJson << "          \"items\": [\n";
        if (!writeItems("            ")) return false;
        layerJson << "          ]\n        }\n";
      } else {
        error = "layer \"" + layer.name + "\" is empty";
        return false;
      }

      layerJson << "      }";
      return true;
    };

    for (const auto& layer : event.layers) {
      if (!appendLayer(layer, {})) return false;
    }

    bool firstGroup = true;
    for (const auto& group : event.groups) {
      if (group.id.empty() || group.id == "(no id)") {
        error = "group \"" + group.name + "\" has no stable id";
        return false;
      }
      if (!firstGroup) groupJson << ",\n";
      firstGroup = false;
      groupJson << "      {\n";
      groupJson << "        \"id\": " << jsonString(group.id) << ",\n";
      groupJson << "        \"name\": " << jsonString(group.name);
      if (group.gainDb != 0) {
        groupJson << ",\n        \"gainDb\": " << number(group.gainDb);
      }
      if (group.pan != 0) {
        groupJson << ",\n        \"pan\": " << number(group.pan);
      }
      if (!group.fx.empty()) {
        groupJson << ",\n        \"fx\": [\n";
        writeFxArray(groupJson, group.fx, "          ");
        groupJson << "        ]";
      }
      if (!group.extFx.empty()) {
        groupJson << ",\n        \"extensions\": ";
        writeExtensions(groupJson, group.extFx, "        ");
      }
      groupJson << "\n      }";

      for (const auto& layer : group.layers) {
        if (!appendLayer(layer, group.id)) return false;
      }
    }

    json << "    {\n";
    json << "      \"id\": " << jsonString(event.id) << ",\n";
    json << "      \"name\": " << jsonString(event.name) << ",\n";
    json << "      \"type\": " << jsonString(event.type) << ",\n";
    if (event.defaultCrossfadeSec > 0) {
      json << "      \"defaultCrossfadeSec\": " << number(event.defaultCrossfadeSec)
           << ",\n";
    }
    if (event.edgeFadeSec > 0) {
      json << "      \"edgeFadeSec\": " << number(event.edgeFadeSec) << ",\n";
    }
    if (event.cooldownSec > 0) {
      json << "      \"cooldownSec\": " << number(event.cooldownSec) << ",\n";
    }
    if (event.type == "timeline") {
      json << "      \"duration\": " << number(duration) << ",\n";
      json << "      \"startSegmentId\": " << jsonString(event.startSegmentId) << ",\n";
      json << "      \"segments\": [\n";
      for (std::size_t index = 0; index < event.segments.size(); index += 1) {
        const auto& segment = event.segments[index];
        json << "        {\n";
        json << "          \"id\": " << jsonString(segment.id) << ",\n";
        json << "          \"name\": " << jsonString(segment.name) << ",\n";
        json << "          \"start\": " << number(segment.start) << ",\n";
        json << "          \"end\": " << number(segment.end) << ",\n";
        json << "          \"loop\": " << (segment.loop ? "true" : "false") << "\n";
        json << "        }";
        if (index + 1 < event.segments.size()) json << ',';
        json << "\n";
      }
      json << "      ],\n";
    }
    if (!event.fx.empty()) {
      json << "      \"fx\": [\n";
      writeFxArray(json, event.fx, "        ");
      json << "      ],\n";
    }
    if (!event.groups.empty()) {
      json << "      \"groups\": [\n" << groupJson.str() << "\n      ],\n";
    }
    if (!event.extFx.empty()) {
      json << "      \"extensions\": ";
      writeExtensions(json, event.extFx, "      ");
      json << ",\n";
    }
    if (!parameterSpecs.empty()) {
      json << "      \"parameters\": ";
      writeParameterArray(json, parameterSpecs, "      ");
      json << ",\n";
    }
    json << "      \"layers\": [\n" << layerJson.str() << "      ]\n";
    json << "    }";
    if (eventIndex + 1 < bank.events.size()) json << ',';
    json << "\n";
  }

  json << "  ]\n}\n";

  std::ofstream stream(bankDirectory / "bank.json", std::ios::trunc);
  if (!stream) {
    error = "could not write " + (bankDirectory / "bank.json").string();
    return false;
  }
  stream << json.str();
  if (!stream) {
    error = "failed while writing " + (bankDirectory / "bank.json").string();
    return false;
  }

  Requirements requirements;
  gatherRequirements(bank, requirements);
  if (!writeRequirements(bank, bankDirectory, options, requirements, error)) {
    return false;
  }
  return true;
}

}  // namespace sprout::exporting

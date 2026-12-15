#include "layout/layout.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <random>
#include <set>
#include <sstream>
#include <utility>

#include "metadata/metadata.h"

namespace sprout::layout {
namespace {

std::vector<int> trackDepths(const std::vector<TrackSnapshot>& tracks) {
  std::vector<int> depths(tracks.size(), 0);
  int depth = 0;

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    depths[index] = depth;
    depth += tracks[index].folderDelta;
    if (depth < 0) depth = 0;
  }

  return depths;
}

std::string effectiveSlug(const std::string& stored, const std::string& name,
                          const std::string& context, const char* key,
                          ProjectLayout& layout) {
  if (!stored.empty()) {
    if (!metadata::isValidSlug(stored)) {
      layout.errors.push_back(
          context + ": " + key + " \"" + stored +
          "\" is not a valid slug (use lowercase letters, digits and single hyphens, or run "
          "Sprout: Prepare stable IDs)");
    }
    return stored;
  }

  const std::string fallback = slugify(name.empty() ? "item" : name);
  layout.warnings.push_back(context + ": missing " + key + "; using \"" + fallback +
                            "\" until Sprout: Prepare stable IDs");
  return fallback;
}

void addLayer(ProjectLayout& layout, const TrackSnapshot& track,
              std::vector<LayoutLayer>& destination,
              std::set<std::string>& layerSlugs) {
  LayoutLayer layer;
  layer.name = track.name;
  layer.trackIndex = track.trackIndex;
  layer.itemCount = track.itemCount;
  layer.laneCount = track.laneCount;
  layer.fixedLanes = track.fixedLanes;
  layer.trackFxCount = track.trackFxCount;
  layer.parentFxCount = track.parentFxCount;
  layer.gainDb = track.gainDb;
  layer.pan = track.pan;
  layer.playlistMode = track.playlistMode;
  layer.avoidImmediateRepeat = track.avoidImmediateRepeat;
  layer.playlistSelector = track.playlistSelector;
  layer.playlistDefaultGroup = track.playlistDefaultGroup;
  layer.scatterRate = track.scatterRate;
  layer.scatterRateRandom = track.scatterRateRandom;
  layer.scatterMaxCount = track.scatterMaxCount;
  layer.scatterMaxConcurrent = track.scatterMaxConcurrent;
  layer.scatterPanSpread = track.scatterPanSpread;
  layer.scatterGainRandomDb = track.scatterGainRandomDb;
  layer.scatterPitchRandomSemitones = track.scatterPitchRandomSemitones;
  layer.scatterCooldownSec = track.scatterCooldownSec;
  layer.scatterAvoidRepeat = track.scatterAvoidRepeat;

  layer.id = track.layerId.empty() ? "(no id)" : track.layerId;
  if (track.layerId.empty()) {
    layout.warnings.push_back("layer \"" + track.name +
                              "\" has no stable id; run Sprout: Prepare stable IDs");
  } else if (!metadata::isValidId(track.layerId)) {
    layout.errors.push_back("layer \"" + track.name + "\": " + metadata::kLayerIdKey +
                            " \"" + track.layerId + "\" is not a valid id");
  }

  const std::string context = "layer \"" + track.name + "\"";
  layer.slug = effectiveSlug(track.layerSlug, track.name, context,
                             metadata::kLayerSlugKey, layout);
  if (!layerSlugs.insert(layer.slug).second) {
    layout.errors.push_back("layer slug \"" + layer.slug +
                            "\" is used by more than one layer in the event");
  }

  const bool playlist = track.laneCount > 1 || track.fixedLanes > 1;
  if (track.scatter) {
    layer.mode = "scatter";
  } else if (playlist) {
    layer.mode = "playlist";
  } else if (track.itemCount > 1) {
    layer.mode = "scatter";
  } else if (track.itemCount == 1) {
    layer.mode = "audio";
  } else {
    layer.mode = "empty";
  }

  if (layer.mode == "playlist") {
    const std::string& mode = layer.playlistMode;
    if (mode != "random" && mode != "shuffle" && mode != "round_robin" &&
        mode != "concurrent") {
      layout.errors.push_back("layer \"" + track.name + "\": " +
                              metadata::kPlaylistModeKey + " \"" + mode +
                              "\" must be random, shuffle, round_robin or concurrent");
    }
    if (!layer.playlistSelector.empty() &&
        !metadata::isValidParameterName(layer.playlistSelector)) {
      layout.errors.push_back(
          "layer \"" + track.name + "\": " + metadata::kPlaylistSelectorKey +
          " \"" + layer.playlistSelector + "\" is not a valid selector name");
    }
    const auto validGroup = [](const std::string& value) {
      if (value.empty() || value.size() > 64) return false;
      const auto validFirst = [](unsigned char c) {
        return std::isalnum(c) != 0;
      };
      if (!validFirst(static_cast<unsigned char>(value.front()))) return false;
      for (const unsigned char c : value) {
        if (std::isalnum(c) == 0 && c != '.' && c != '_' && c != '-') {
          return false;
        }
      }
      return true;
    };
    if (!layer.playlistDefaultGroup.empty() &&
        !validGroup(layer.playlistDefaultGroup)) {
      layout.errors.push_back(
          "layer \"" + track.name + "\": " + metadata::kPlaylistDefaultGroupKey +
          " \"" + layer.playlistDefaultGroup + "\" is not a valid group name");
    }
  }

  if (layer.mode == "scatter") {
    if (layer.scatterRate < 0) {
      layout.errors.push_back("layer \"" + track.name + "\": " +
                              metadata::kScatterRateKey +
                              " must be zero or positive");
    }
    if (layer.scatterRateRandom < 0 || layer.scatterRateRandom > 1) {
      layout.errors.push_back("layer \"" + track.name + "\": " +
                              metadata::kScatterRateRandomKey +
                              " must be between 0 and 1");
    }
    if (layer.scatterMaxCount < 0 || layer.scatterMaxConcurrent < 0) {
      layout.errors.push_back("layer \"" + track.name +
                              "\": scatter counts must be zero or positive");
    }
    if (layer.scatterPanSpread < 0 || layer.scatterPanSpread > 1) {
      layout.errors.push_back("layer \"" + track.name + "\": " +
                              metadata::kScatterPanSpreadKey +
                              " must be between 0 and 1");
    }
    if (layer.scatterGainRandomDb < 0 || layer.scatterPitchRandomSemitones < 0 ||
        layer.scatterCooldownSec < 0) {
      layout.errors.push_back("layer \"" + track.name +
                              "\": scatter randomisation and cooldown must be "
                              "zero or positive");
    }
  }

  std::set<std::string> variationSlugs;
  std::set<int> lanes;

  for (const auto& source : track.variations) {
    LayoutVariation variation = source;
    if (variation.group.empty()) {
      const auto fallback = track.playlistGroups.find(variation.lane);
      if (fallback != track.playlistGroups.end()) {
        variation.group = fallback->second;
      }
    }
    const std::string variationContext =
        "variation \"" + (source.name.empty() ? source.slug : source.name) + "\"";

    variation.id = source.id.empty() ? "(no id)" : source.id;
    if (source.id.empty()) {
      layout.warnings.push_back(variationContext +
                                " has no stable id; run Sprout: Prepare stable IDs");
    } else if (!metadata::isValidId(source.id)) {
      layout.errors.push_back(variationContext + ": " + metadata::kVariationIdKey +
                              " \"" + source.id + "\" is not a valid id");
    }

    variation.slug = effectiveSlug(source.slug, source.name, variationContext,
                                   metadata::kVariationSlugKey, layout);
    if (!variationSlugs.insert(variation.slug).second) {
      layout.errors.push_back("variation slug \"" + variation.slug +
                              "\" is used by more than one variation in layer \"" +
                              track.name + "\"");
    }

    if (variation.audio.empty()) {
      layout.errors.push_back(variationContext + " has no audio source");
    }
    if (source.weight <= 0) {
      layout.errors.push_back(variationContext + ": " +
                              metadata::kVariationWeightKey +
                              " must be greater than zero");
    }
    if (!source.group.empty()) {
      bool validGroup = source.group.size() <= 64 &&
                        std::isalnum(static_cast<unsigned char>(source.group.front())) != 0;
      for (const unsigned char c : source.group) {
        if (std::isalnum(c) == 0 && c != '.' && c != '_' && c != '-') {
          validGroup = false;
        }
      }
      if (!validGroup) {
        layout.errors.push_back(variationContext + ": " +
                                metadata::kVariationGroupKey + " \"" +
                                source.group + "\" is not a valid group name");
      }
    }
    if (layer.mode == "playlist" && !lanes.insert(variation.lane).second) {
      layout.warnings.push_back("layer \"" + track.name + "\" has more than one item in "
                                "lane " +
                                std::to_string(variation.lane) +
                                "; the first one is used as the variation");
      continue;
    }

    layer.variations.push_back(variation);
  }

  if (layer.mode == "playlist") {
    bool hasGroups = false;
    bool hasDefaultGroup = false;
    for (const auto& variation : layer.variations) {
      if (variation.group.empty()) continue;
      hasGroups = true;
      if (variation.group == layer.playlistDefaultGroup) hasDefaultGroup = true;
    }
    if (hasGroups && layer.playlistSelector.empty()) {
      layout.errors.push_back(
          "layer \"" + track.name +
          "\" labels variations with groups but has no " +
          metadata::kPlaylistSelectorKey);
    }
    if (!layer.playlistDefaultGroup.empty() && !hasDefaultGroup) {
      layout.errors.push_back(
          "layer \"" + track.name + "\": " + metadata::kPlaylistDefaultGroupKey +
          " \"" + layer.playlistDefaultGroup +
          "\" matches no variation group in the layer");
    }
  }

  if (track.itemCount == 0) {
    layout.warnings.push_back("layer \"" + track.name + "\" has no audio items");
  }

  destination.push_back(layer);
}

bool isFolder(const TrackSnapshot& track) { return track.folderDelta > 0; }

void addIssues(ProjectLayout& layout, const std::string& context,
               const std::vector<metadata::Issue>& issues) {
  for (const auto& issue : issues) {
    std::string text = context + issue.message;
    if (issue.severity == metadata::Severity::Error) {
      layout.errors.push_back(std::move(text));
    } else {
      layout.warnings.push_back(std::move(text));
    }
  }
}

std::vector<LayoutFx> parseFxSpec(const std::string& spec, const std::string& context,
                                  ProjectLayout& layout) {
  std::vector<LayoutFx> fx;
  std::vector<metadata::Issue> issues;
  if (metadata::parseFxChain(spec, fx, issues)) return fx;

  // Recover projects written before the add-FX id bug. The preview can keep
  // running; opening the FX editor persists the recovered chain.
  const std::string repaired = metadata::repairMissingFxIds(spec);
  if (repaired != spec) {
    std::vector<LayoutFx> repairedFx;
    std::vector<metadata::Issue> repairedIssues;
    if (metadata::parseFxChain(repaired, repairedFx, repairedIssues)) {
      layout.warnings.push_back(context +
                                ": recovered missing FX ids; open the FX editor "
                                "to save them");
      return repairedFx;
    }
  }

  for (const auto& issue : issues) {
    layout.errors.push_back(context + ": " + issue.message);
  }
  return fx;
}

void addFx(ProjectLayout& layout, const std::string& context,
           const std::vector<LayoutFx>& fx, std::set<std::string>& fxIds,
           std::vector<LayoutFx>& destination) {
  for (const auto& processor : fx) {
    if (!fxIds.insert(processor.id).second) {
      layout.errors.push_back(context + ": FX id \"" + processor.id +
                              "\" is used by more than one processor in the event");
      continue;
    }
    destination.push_back(processor);
  }
}

/** Decode `SPROUT_EXT_FX` and add it, enforcing event-wide processor id uniqueness. */
void addExtFx(ProjectLayout& layout, const std::string& context, const std::string& spec,
              std::set<std::string>& fxIds, std::vector<LayoutExtFx>& destination) {
  std::vector<LayoutExtFx> parsed;
  std::vector<metadata::Issue> issues;
  metadata::parseExtFxChain(spec, parsed, issues);
  addIssues(layout, context, issues);

  for (const auto& processor : parsed) {
    if (!fxIds.insert(processor.id).second) {
      layout.errors.push_back(context + ": FX id \"" + processor.id +
                              "\" is used by more than one processor in the event");
      continue;
    }
    destination.push_back(processor);
  }
}

/**
 * Event parameters can be authored on the event folder or on group folders but
 * share event scope (PAR-3, PAR-4). Check names, target bindings and owner
 * existence after every folder in the event has been parsed.
 */
void finalizeEventParameters(LayoutEvent& event, ProjectLayout& layout) {
  std::set<std::string> layerIds;
  std::set<std::string> groupIds;
  std::set<std::string> fxIds;

  for (const auto& layer : event.layers) {
    if (layer.id != "(no id)") layerIds.insert(layer.id);
  }
  for (const auto& processor : event.fx) fxIds.insert(processor.id);
  for (const auto& processor : event.extFx) fxIds.insert(processor.id);
  for (const auto& group : event.groups) {
    if (group.id != "(no id)") groupIds.insert(group.id);
    for (const auto& layer : group.layers) {
      if (layer.id != "(no id)") layerIds.insert(layer.id);
    }
    for (const auto& processor : group.fx) fxIds.insert(processor.id);
    for (const auto& processor : group.extFx) fxIds.insert(processor.id);
  }

  std::set<std::string> names;
  std::set<std::string> targets;
  const auto visit = [&](const LayoutParameter& parameter,
                         const std::string& context) {
    const std::string label =
        context + " parameter \"" +
        (parameter.name.empty() ? parameter.id : parameter.name) + "\"";
    if (!parameter.name.empty() && !names.insert(parameter.name).second) {
      layout.errors.push_back(label + ": name is used more than once in event \"" +
                              event.name + "\"");
    }
    if (!parameter.hasTarget) return;

    const std::string targetKey = metadata::parameterTargetKey(parameter);
    if (!targetKey.empty() && !targets.insert(targetKey).second) {
      layout.errors.push_back(label +
                              ": target is driven by more than one parameter in "
                              "event \"" +
                              event.name + "\"");
    }

    const metadata::ParameterTarget& target = parameter.target;
    if (target.scope == "layer" && layerIds.count(target.layerId) == 0) {
      layout.errors.push_back(label + ": target layer \"" + target.layerId +
                              "\" does not exist in event \"" + event.name + "\"");
    } else if (target.scope == "group" &&
               groupIds.count(target.groupId) == 0) {
      layout.errors.push_back(label + ": target group \"" + target.groupId +
                              "\" does not exist in event \"" + event.name + "\"");
    } else if (target.scope == "fx" && fxIds.count(target.fxId) == 0) {
      layout.errors.push_back(label + ": target FX \"" + target.fxId +
                              "\" does not exist in event \"" + event.name + "\"");
    }
  };

  for (const auto& parameter : event.parameters) {
    visit(parameter, "event \"" + event.name + "\"");
  }
  for (const auto& group : event.groups) {
    for (const auto& parameter : group.parameters) {
      visit(parameter, "group \"" + group.name + "\"");
    }
  }
}

}  // namespace

ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks) {
  return detectLayout(tracks, {});
}

ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks,
                           const std::vector<RegionSnapshot>& regions) {
  ProjectLayout layout;
  layout.regions = regions;
  const std::vector<int> depths = trackDepths(tracks);
  std::vector<bool> consumed(tracks.size(), false);
  std::set<std::string> bankIds;

  std::map<std::string, const RegionSnapshot*> regionByGuid;
  for (const auto& region : regions) regionByGuid[region.guid] = &region;

  int timelineEvents = 0;
  std::map<std::string, int> regionUsage;

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    const TrackSnapshot& track = tracks[index];

    if (!track.bankId.empty() && depths[index] != 0) {
      layout.errors.push_back("bank \"" + track.name +
                              "\" has a bank id but is not a top-level folder");
    }

    if (depths[index] != 0) continue;
    if (!isFolder(track) && track.bankId.empty()) continue;

    // A top-level folder carrying an event id but no bank id is an orphan event;
    // the final scan reports it. Everything else top-level is a bank folder.
    if (!track.eventId.empty() && track.bankId.empty()) continue;

    metadata::Fields bankFields;
    if (!track.bankId.empty()) bankFields[metadata::kBankIdKey] = track.bankId;
    if (!track.bankName.empty()) bankFields[metadata::kBankNameKey] = track.bankName;
    if (!track.bankReverbSend.empty()) {
      bankFields[std::string(metadata::kBankParameterPrefix) + "reverbSend"] =
          track.bankReverbSend;
    }
    if (!track.paramsSpec.empty()) bankFields[metadata::kParamsKey] = track.paramsSpec;

    metadata::BankMetadata bankMetadata;
    std::vector<metadata::Issue> bankIssues;
    metadata::parseBank(bankFields, bankMetadata, bankIssues);
    addIssues(layout, "bank folder \"" + track.name + "\": ", bankIssues);

    if (!bankMetadata.id.empty() && !bankIds.insert(bankMetadata.id).second) {
      layout.errors.push_back("bank id \"" + bankMetadata.id +
                              "\" is used by more than one bank");
    }

    LayoutBank bank;
    bank.id = bankMetadata.id.empty() ? "(no id)" : bankMetadata.id;
    bank.name = bankMetadata.name.empty() ? track.name : bankMetadata.name;
    bank.slug = slugify(bank.name);
    bank.parameterSpecs = bankMetadata.parameterSpecs;
    bank.trackIndex = static_cast<int>(index);
    for (const auto& parameter : bankMetadata.parameters) {
      if (parameter.first != "reverbSend") {
        layout.warnings.push_back("bank folder \"" + track.name + "\": parameter \"" +
                                  parameter.first +
                                  "\" has no v1 bank property and is not exported");
        continue;
      }
      char* end = nullptr;
      const double value = std::strtod(parameter.second.c_str(), &end);
      if (end == parameter.second.c_str() || *end != '\0' ||
          !std::isfinite(value) || value < 0 || value > 1) {
        layout.errors.push_back("bank folder \"" + track.name +
                                "\": reverbSend must be a number between 0 and 1");
        continue;
      }
      bank.parameters["reverbSend"] = value;
    }

    // Bank FX have no v1 scope (EXP-31): a REAPER plugin or a declared
    // SPROUT_FX chain on the bank folder blocks export instead of being baked.
    if (track.trackFxCount > 0) {
      layout.errors.push_back("bank folder \"" + track.name +
                              "\" has FX; bank FX have no v1 scope — bypass or remove them "
                              "before export");
    }
    if (!track.fxSpec.empty()) {
      layout.errors.push_back("bank folder \"" + track.name + "\" declares " +
                              metadata::kFxKey + "; bank FX have no v1 scope");
    }
    consumed[index] = true;

    std::set<std::string> eventIds;
    std::set<std::string> eventSlugs;
    std::set<std::string> layerSlugs;
    std::set<std::string> groupIds;
    std::set<std::string> fxIds;
    LayoutEvent* event = nullptr;
    LayoutGroup* group = nullptr;
    bool warnedNestedGroup = false;

    std::size_t child = index + 1;
    for (; child < tracks.size() && depths[child] > 0; child += 1) {
      const TrackSnapshot& entry = tracks[child];
      consumed[child] = true;

      if (depths[child] == 1 && (isFolder(entry) || !entry.eventId.empty())) {
        if (event != nullptr) finalizeEventParameters(*event, layout);
        event = nullptr;
        group = nullptr;
        warnedNestedGroup = false;
        layerSlugs.clear();
        groupIds.clear();
        fxIds.clear();

        metadata::Fields eventFields;
        if (!entry.eventId.empty()) eventFields[metadata::kEventIdKey] = entry.eventId;
        if (!entry.eventType.empty()) {
          eventFields[metadata::kEventTypeKey] = entry.eventType;
        }
        if (!entry.paramsSpec.empty()) {
          eventFields[metadata::kParamsKey] = entry.paramsSpec;
        }

        metadata::EventMetadata eventMetadata;
        std::vector<metadata::Issue> eventIssues;
        metadata::parseEvent(eventFields, eventMetadata, eventIssues);
        addIssues(layout, "event \"" + entry.name + "\": ", eventIssues);

        if (!eventMetadata.id.empty() && !eventIds.insert(eventMetadata.id).second) {
          layout.errors.push_back("event id \"" + eventMetadata.id +
                                  "\" is used by more than one event in bank \"" +
                                  bank.name + "\"");
        }

        LayoutEvent parsed;
        parsed.id = eventMetadata.id.empty() ? "(no id)" : eventMetadata.id;
        parsed.name = entry.name;
        parsed.type = eventMetadata.type.empty() ? "action" : eventMetadata.type;
        parsed.startSegmentId = entry.startSegmentId;
        parsed.defaultCrossfadeSec = entry.defaultCrossfadeSec;
        parsed.edgeFadeSec = entry.edgeFadeSec;
        parsed.cooldownSec = entry.eventCooldownSec;
        parsed.parameters = eventMetadata.parameters;
        parsed.trackIndex = static_cast<int>(child);
        if (parsed.defaultCrossfadeSec < 0) {
          layout.warnings.push_back("event \"" + entry.name +
                                    "\": default crossfade must be zero or positive");
          parsed.defaultCrossfadeSec = 0;
        }
        if (parsed.edgeFadeSec < 0 || parsed.edgeFadeSec > 0.1) {
          layout.warnings.push_back(
              "event \"" + entry.name + "\": edge fade must be between 0 and 0.1 s");
          parsed.edgeFadeSec = std::clamp(parsed.edgeFadeSec, 0.0, 0.1);
        }
        if (parsed.cooldownSec < 0) {
          layout.warnings.push_back("event \"" + entry.name +
                                    "\": cooldown must be zero or positive");
          parsed.cooldownSec = 0;
        }
        parsed.slug = effectiveSlug(entry.eventSlug, entry.name,
                                    "event \"" + entry.name + "\"",
                                    metadata::kEventSlugKey, layout);
        if (!eventSlugs.insert(parsed.slug).second) {
          layout.errors.push_back("event slug \"" + parsed.slug +
                                  "\" is used by more than one event in bank \"" +
                                  bank.name + "\"");
        }

        if (parsed.type == "timeline") timelineEvents += 1;

        std::set<std::string> segmentIds;
        for (const auto& assignment : entry.segments) {
          const auto regionEntry = regionByGuid.find(assignment.first);
          if (regionEntry == regionByGuid.end()) {
            layout.warnings.push_back("event \"" + entry.name +
                                      "\": segment metadata references region " +
                                      assignment.first + ", which does not exist");
            continue;
          }

          const RegionSnapshot& region = *regionEntry->second;
          regionUsage[assignment.first] += 1;

          metadata::Fields segmentFields;
          if (!assignment.second.id.empty()) {
            segmentFields[metadata::kSegmentIdKey] = assignment.second.id;
          }
          if (!assignment.second.loop.empty()) {
            segmentFields[metadata::kSegmentLoopKey] = assignment.second.loop;
          }

          metadata::SegmentMetadata segmentMetadata;
          std::vector<metadata::Issue> segmentIssues;
          metadata::parseSegment(segmentFields, segmentMetadata, segmentIssues);
          addIssues(layout,
                    "event \"" + entry.name + "\", region \"" + region.name + "\": ",
                    segmentIssues);

          if (segmentMetadata.id.empty()) continue;
          if (!segmentIds.insert(segmentMetadata.id).second) {
            layout.errors.push_back("segment id \"" + segmentMetadata.id +
                                    "\" is used by more than one region in event \"" +
                                    entry.name + "\"");
            continue;
          }
          if (region.name.empty()) {
            layout.errors.push_back("region " + assignment.first + " used by event \"" +
                                    entry.name + "\" has no name");
          }
          if (region.start >= region.end) {
            layout.errors.push_back("region \"" + region.name +
                                    "\" has a start that is not before its end");
          }

          LayoutSegment segment;
          segment.id = segmentMetadata.id;
          segment.name = region.name;
          segment.regionGuid = region.guid;
          segment.start = region.start;
          segment.end = region.end;
          segment.loop = segmentMetadata.loop;
          parsed.segments.push_back(segment);
        }

        std::sort(parsed.segments.begin(), parsed.segments.end(),
                  [](const LayoutSegment& left, const LayoutSegment& right) {
                    if (left.start != right.start) return left.start < right.start;
                    return left.id < right.id;
                  });

        for (std::size_t segmentIndex = 1; segmentIndex < parsed.segments.size();
             segmentIndex += 1) {
          const LayoutSegment& previous = parsed.segments[segmentIndex - 1];
          const LayoutSegment& current = parsed.segments[segmentIndex];
          if (current.start < previous.end) {
            layout.errors.push_back("segments \"" + previous.id + "\" and \"" +
                                    current.id + "\" overlap in event \"" + entry.name +
                                    "\"");
          }
        }

        if (parsed.type == "action" && !parsed.segments.empty()) {
          layout.warnings.push_back("action event \"" + entry.name +
                                    "\" has segment metadata; action events have no segments");
        } else if (parsed.type == "timeline") {
          if (parsed.segments.empty()) {
            layout.warnings.push_back("timeline event \"" + entry.name +
                                      "\" has no segments");
          } else if (parsed.startSegmentId.empty()) {
            layout.errors.push_back("timeline event \"" + entry.name +
                                    "\" has segments but no start segment");
          } else if (segmentIds.find(parsed.startSegmentId) == segmentIds.end()) {
            layout.errors.push_back("start segment \"" + parsed.startSegmentId +
                                    "\" is not one of the event's segments");
          }
        }

        addFx(layout, "event \"" + entry.name + "\"",
              parseFxSpec(entry.fxSpec, "event \"" + entry.name + "\"", layout), fxIds,
              parsed.fx);
        addExtFx(layout, "event \"" + entry.name + "\"", entry.extFxSpec, fxIds,
                 parsed.extFx);

        bank.events.push_back(parsed);
        event = &bank.events.back();
        continue;
      }

      if (depths[child] == 1) {
        layout.warnings.push_back("track \"" + entry.name + "\" sits directly in bank \"" +
                                  bank.name + "\" outside any event");
        event = nullptr;
        group = nullptr;
        continue;
      }

      if (event == nullptr) {
        layout.warnings.push_back("track \"" + entry.name +
                                  "\" is nested without an enclosing event folder");
        continue;
      }

      if (!entry.eventId.empty()) {
        layout.errors.push_back("event \"" + entry.name +
                                "\" is nested inside another event; events sit directly under a bank");
      }

      if (depths[child] == 2 && isFolder(entry)) {
        LayoutGroup parsed;
        parsed.name = entry.name;
        parsed.id = entry.groupId;
        parsed.gainDb = entry.gainDb;
        parsed.pan = entry.pan;
        parsed.trackIndex = static_cast<int>(child);
        if (parsed.id.empty()) {
          layout.warnings.push_back("group \"" + entry.name +
                                    "\" has no stable id; run Sprout: Prepare stable IDs");
          parsed.id = "(no id)";
        } else if (!metadata::isValidId(parsed.id)) {
          layout.errors.push_back("group \"" + entry.name + "\": " + metadata::kGroupIdKey +
                                  " \"" + parsed.id + "\" is not a valid id");
        } else if (!groupIds.insert(parsed.id).second) {
          layout.errors.push_back("group id \"" + parsed.id +
                                  "\" is used by more than one group in event \"" +
                                  entry.name + "\"");
        }
        addFx(layout, "group \"" + entry.name + "\"",
              parseFxSpec(entry.fxSpec, "group \"" + entry.name + "\"", layout), fxIds,
              parsed.fx);
        addExtFx(layout, "group \"" + entry.name + "\"", entry.extFxSpec, fxIds,
                 parsed.extFx);
        if (!entry.paramsSpec.empty()) {
          std::vector<metadata::Issue> groupIssues;
          metadata::parseParameters(entry.paramsSpec, parsed.parameters, groupIssues);
          addIssues(layout, "group \"" + entry.name + "\": ", groupIssues);
        }
        event->groups.push_back(parsed);
        group = &event->groups.back();
        warnedNestedGroup = false;
        continue;
      }

      if (depths[child] == 2) {
        addLayer(layout, entry, event->layers, layerSlugs);
        group = nullptr;
        continue;
      }

      if (isFolder(entry) && !warnedNestedGroup) {
        layout.warnings.push_back("group \"" + entry.name +
                                  "\" is nested inside another group; layers attach to the outer group");
        warnedNestedGroup = true;
      }

      if (group != nullptr) addLayer(layout, entry, group->layers, layerSlugs);
      else addLayer(layout, entry, event->layers, layerSlugs);
    }

    if (event != nullptr) finalizeEventParameters(*event, layout);

    if (bank.events.empty()) {
      layout.warnings.push_back("bank \"" + bank.name + "\" contains no event folders");
    }

    layout.banks.push_back(bank);
    index = child - 1;
  }

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    if (!tracks[index].eventId.empty() && !consumed[index]) {
      layout.errors.push_back("event \"" + tracks[index].name +
                              "\" is not inside a bank folder");
    }
  }

  if (timelineEvents > 0) {
    for (const auto& region : regions) {
      const auto usage = regionUsage.find(region.guid);
      if (usage == regionUsage.end()) {
        layout.warnings.push_back("region \"" + region.name + "\" (" + region.guid +
                                  ") is not assigned to any timeline event");
      } else if (usage->second > 1) {
        layout.warnings.push_back("region \"" + region.name +
                                  "\" is used by more than one event");
      }
    }
  }

  return layout;
}

std::string describeLayout(const ProjectLayout& layout) {
  std::ostringstream out;
  out << "Sprout layout: " << layout.banks.size() << " bank(s)\n";

  for (const auto& bank : layout.banks) {
    out << "  bank \"" << bank.name << "\" [" << bank.id << "]\n";

    for (const auto& event : bank.events) {
      out << "    event \"" << event.name << "\" (" << event.type << ") [" << event.id
          << "] slug=" << event.slug << "\n";

      if (!event.segments.empty()) {
        out << std::fixed << std::setprecision(3);
        out << "      start segment: "
            << (event.startSegmentId.empty() ? "(none)" : event.startSegmentId) << "\n";
        for (const auto& segment : event.segments) {
          out << "      segment \"" << segment.name << "\" [" << segment.id << "] "
              << segment.start << "-" << segment.end;
          if (segment.loop) out << " loop";
          out << "\n";
        }
      }

      const auto layer = [&out](const LayoutLayer& value, const char* indent) {
        out << indent << "layer \"" << value.name << "\" [" << value.id << "] slug="
            << value.slug << ": ";
        if (value.mode == "playlist") {
          out << "playlist, " << value.variations.size() << " variation(s)\n";
        } else if (value.mode == "scatter") {
          out << "scatter, " << value.itemCount << " item(s)\n";
        } else if (value.mode == "audio") {
          out << "audio, 1 item\n";
        } else {
          out << "empty\n";
        }

        if (value.mode == "playlist" || value.mode == "audio") {
          for (const auto& variation : value.variations) {
            out << indent << "  variation \"" << variation.name << "\" ["
                << variation.id << "] slug=" << variation.slug;
            if (value.mode == "playlist") out << " lane=" << variation.lane;
            out << "\n";
          }
        }
      };

      for (const auto& value : event.layers) layer(value, "      ");

      for (const auto& group : event.groups) {
        out << "      group \"" << group.name << "\" [" << group.id << "]\n";
        for (const auto& value : group.layers) layer(value, "        ");
      }
    }
  }

  if (!layout.errors.empty()) {
    out << "  errors:\n";
    for (const auto& error : layout.errors) out << "    - " << error << "\n";
  }

  if (!layout.warnings.empty()) {
    out << "  warnings:\n";
    for (const auto& warning : layout.warnings) out << "    - " << warning << "\n";
  }

  return out.str();
}

bool hasBlockingErrors(const ProjectLayout& layout) { return !layout.errors.empty(); }

int finalFolderDepth(const std::vector<int>& deltas) {
  int depth = 0;
  for (const int delta : deltas) {
    depth += delta;
    if (depth < 0) depth = 0;
  }
  return depth;
}

int folderDepthAdjustment(const std::vector<int>& deltas, int targetDepth) {
  return targetDepth - finalFolderDepth(deltas);
}

std::string slugify(const std::string& text) {
  const auto isAlphaNumeric = [](unsigned char value) {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9');
  };

  std::string slug;
  bool pendingDash = false;

  for (const unsigned char value : text) {
    if (isAlphaNumeric(value)) {
      if (pendingDash && !slug.empty()) slug.push_back('-');
      pendingDash = false;
      slug.push_back(static_cast<char>(value >= 'A' && value <= 'Z' ? value - 'A' + 'a' : value));
    } else {
      pendingDash = true;
    }
  }

  return slug.empty() ? "bank" : slug;
}

std::string uniqueSlug(const std::string& base, const std::vector<std::string>& existing) {
  const std::string root = slugify(base);
  const auto taken = [&existing](const std::string& value) {
    return std::find(existing.begin(), existing.end(), value) != existing.end();
  };

  if (!taken(root)) return root;

  for (int suffix = 2;; suffix += 1) {
    const std::string candidate = root + "-" + std::to_string(suffix);
    if (!taken(candidate)) return candidate;
  }
}

std::string makeUuidV7(std::uint64_t unixMilliseconds, std::uint64_t randomA,
                       std::uint64_t randomB) {
  const std::uint64_t timestamp = unixMilliseconds & 0xFFFFFFFFFFFFULL;
  const std::uint64_t randA = randomA & 0xFFFULL;
  const std::uint64_t randB = randomB & 0x3FFFFFFFFFFFFFFFULL;

  char buffer[37] = {};
  std::snprintf(buffer, sizeof(buffer), "%08llx-%04llx-7%03llx-%04llx-%012llx",
                static_cast<unsigned long long>((timestamp >> 16) & 0xFFFFFFFFULL),
                static_cast<unsigned long long>(timestamp & 0xFFFFULL),
                static_cast<unsigned long long>(randA),
                static_cast<unsigned long long>(0x8000ULL | ((randB >> 48) & 0x3FFFULL)),
                static_cast<unsigned long long>(randB & 0xFFFFFFFFFFFFULL));
  return buffer;
}

std::string newUuidV7() {
  static std::mt19937_64 engine(std::random_device{}());
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
  return makeUuidV7(static_cast<std::uint64_t>(milliseconds), engine(), engine());
}

}  // namespace sprout::layout

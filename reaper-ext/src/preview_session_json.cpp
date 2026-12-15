#include "preview_session_json.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

#include "export/manifest_json.h"

namespace sprout::preview_session {
namespace {

using exporting::jsonString;
using exporting::number;

/**
 * The preview runtime reads the original audio file, so project time has to be
 * mapped onto that file. Items can start anywhere on the REAPER timeline, be
 * trimmed with a source offset and play at a non-unity rate.
 */
struct TimeMap {
  double position = 0;
  double startOffset = 0;
  double playrate = 1;
};

TimeMap mapFor(const layout::LayoutVariation& variation) {
  TimeMap map;
  map.position = variation.position;
  map.startOffset = variation.startOffset;
  map.playrate = variation.playrate > 0 ? variation.playrate : 1;
  return map;
}

TimeMap previewTimeMap(const layout::LayoutEvent& event) {
  const auto mapForLayer = [](const layout::LayoutLayer& layer,
                              TimeMap& map) {
    for (const auto& variation : layer.variations) {
      if (variation.audio.empty()) continue;
      map = mapFor(variation);
      return true;
    }
    return false;
  };

  TimeMap map;
  for (const auto& layer : event.layers) {
    if (mapForLayer(layer, map)) return map;
  }
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) {
      if (mapForLayer(layer, map)) return map;
    }
  }

  if (!event.segments.empty()) {
    map.position = event.segments.front().start;
  }
  return map;
}

double fileTime(const TimeMap& map, double projectTime) {
  return map.startOffset + (projectTime - map.position) * map.playrate;
}

double eventDuration(const layout::LayoutEvent& event, const TimeMap& map) {
  if (event.type == "timeline" && !event.segments.empty()) {
    double end = 0;
    for (const auto& segment : event.segments) {
      end = std::max(end, fileTime(map, segment.end));
    }
    return std::max(0.0, end);
  }

  double duration = 0;
  const auto visit = [&duration](const layout::LayoutLayer& layer) {
    for (const auto& variation : layer.variations) {
      duration = std::max(duration, variation.length);
    }
  };
  for (const auto& layer : event.layers) visit(layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) visit(layer);
  }
  return duration;
}

/** End of the placed items, used as the scatter span for action events. */
double eventContentEnd(const layout::LayoutEvent& event, const TimeMap& map) {
  double end = 0;
  const auto visit = [&end, &map](const layout::LayoutLayer& layer) {
    for (const auto& variation : layer.variations) {
      const double length =
          variation.length > 0 ? variation.length : variation.sourceLength;
      end = std::max(end, fileTime(map, variation.position + length));
    }
  };
  for (const auto& layer : event.layers) visit(layer);
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) visit(layer);
  }
  return std::max(0.0, end);
}

void writeLayer(std::ostringstream& out, const layout::LayoutLayer& layer,
                const std::string& groupId, double span, bool& first,
                const AudioPathResolver& resolveAudio) {
  if (layer.variations.empty()) return;
  if (!first) out << ',';
  first = false;

  out << "{\"id\":" << jsonString(layer.id)
      << ",\"name\":" << jsonString(layer.name) << ",\"startTime\":0";
  if (!groupId.empty()) {
    out << ",\"groupId\":" << jsonString(groupId);
  }
  if (layer.mode == "scatter") {
    out << ",\"duration\":" << number(span);
  }
  if (layer.gainDb != 0) {
    out << ",\"gainDb\":" << number(layer.gainDb);
  }
  if (layer.pan != 0) out << ",\"pan\":" << number(layer.pan);

  const auto writeItems = [&out, &layer, &resolveAudio]() {
    for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
      if (index > 0) out << ',';
      const auto& variation = layer.variations[index];
      out << "{\"id\":" << jsonString(variation.id);
      if (!variation.name.empty()) {
        out << ",\"name\":" << jsonString(variation.name);
      }
      out << ",\"audio\":" << jsonString(resolveAudio(variation.audio));
      if (!variation.group.empty()) {
        out << ",\"group\":" << jsonString(variation.group);
      }
      out << ",\"weight\":" << number(variation.weight);
      // Preview reads the raw source, so item/take volume is carried as a
      // preview-only trim. Exported banks bake it into the variation audio.
      if (variation.gainDb != 0) {
        out << ",\"gainDb\":" << number(variation.gainDb);
      }
      // Muting hides the item from playback but keeps it in the pool and in
      // the selection weights; removing it is an explicit authoring action.
      if (variation.muted) out << ",\"muted\":true";
      // Item fades are baked by export; the preview carries them so audition
      // matches the bounce.
      if (variation.fadeInSec > 0) {
        out << ",\"fadeInSec\":" << number(variation.fadeInSec)
            << ",\"fadeInShape\":" << variation.fadeInShape;
      }
      if (variation.fadeOutSec > 0) {
        out << ",\"fadeOutSec\":" << number(variation.fadeOutSec)
            << ",\"fadeOutShape\":" << variation.fadeOutShape;
      }
      out << '}';
    }
  };

  if (layer.mode == "audio" && layer.variations.size() == 1) {
    const auto& only = layer.variations.front();
    out << ",\"audio\":" << jsonString(resolveAudio(only.audio));
    if (only.fadeInSec > 0) {
      out << ",\"fadeInSec\":" << number(only.fadeInSec)
          << ",\"fadeInShape\":" << only.fadeInShape;
    }
    if (only.fadeOutSec > 0) {
      out << ",\"fadeOutSec\":" << number(only.fadeOutSec)
          << ",\"fadeOutShape\":" << only.fadeOutShape;
    }
  } else if (layer.mode == "scatter") {
    out << ",\"scatter\":{\"spawnRate\":" << number(layer.scatterRate)
        << ",\"spawnRateRandom\":" << number(layer.scatterRateRandom)
        << ",\"maxSpawnCount\":" << layer.scatterMaxCount
        << ",\"maxConcurrent\":" << layer.scatterMaxConcurrent
        << ",\"avoidImmediateRepeat\":"
        << (layer.scatterAvoidRepeat ? "true" : "false")
        << ",\"panSpread\":" << number(layer.scatterPanSpread);
    if (layer.scatterCooldownSec > 0) {
      out << ",\"cooldownSec\":" << number(layer.scatterCooldownSec);
    }
    if (layer.scatterGainRandomDb > 0) {
      out << ",\"gainRandomDb\":" << number(layer.scatterGainRandomDb);
    }
    if (layer.scatterPitchRandomSemitones > 0) {
      out << ",\"pitchRandomSemitones\":"
          << number(layer.scatterPitchRandomSemitones);
    }
    out << ",\"items\":[";
    writeItems();
    out << "]}";
  } else {
    out << ",\"playlist\":{\"mode\":"
        << jsonString(layer.playlistMode.empty() ? "random" : layer.playlistMode)
        << ",\"avoidImmediateRepeat\":"
        << (layer.avoidImmediateRepeat ? "true" : "false");
    if (!layer.playlistSelector.empty()) {
      out << ",\"selector\":" << jsonString(layer.playlistSelector);
    }
    if (!layer.playlistDefaultGroup.empty()) {
      out << ",\"defaultGroup\":" << jsonString(layer.playlistDefaultGroup);
    }
    out << ",\"items\":[";
    writeItems();
    out << "]}";
  }
  out << '}';
}

}  // namespace

std::string buildBankJson(const layout::LayoutBank& bank,
                          const layout::LayoutEvent& event,
                          const AudioPathResolver& resolveAudio) {
  const TimeMap map = previewTimeMap(event);
  const std::vector<metadata::ParameterSpec> bankParameters =
      exporting::bankParameterSpecs(bank);
  const std::vector<metadata::ParameterSpec> eventParameters =
      exporting::mergedEventParameters(event);

  // A scatter layer needs a finite span. Timeline events use the event length;
  // action events use the end of the placed items, matching the export.
  const double span = event.type == "timeline"
                          ? eventDuration(event, map)
                          : eventContentEnd(event, map);

  std::ostringstream out;
  out << "{\n";
  out << "  \"schemaVersion\": \"2.1.0\",\n";
  out << "  \"bankId\": " << jsonString(bank.id) << ",\n";
  out << "  \"name\": " << jsonString(bank.name) << ",\n";
  if (!bankParameters.empty()) {
    out << "  \"parameters\": ";
    exporting::writeParameterArray(out, bankParameters, "  ");
    out << ",\n";
  }
  out << "  \"events\": [{\n";
  out << "    \"id\": " << jsonString(event.id) << ",\n";
  out << "    \"name\": " << jsonString(event.name) << ",\n";
  out << "    \"type\": " << jsonString(event.type) << ",\n";
  out << "    \"duration\": " << number(eventDuration(event, map)) << ",\n";
  out << "    \"startSegmentId\": "
      << jsonString(event.startSegmentId.empty() && !event.segments.empty()
                        ? event.segments.front().id
                        : event.startSegmentId)
      << ",\n";
  out << "    \"defaultCrossfadeSec\": "
      << number(event.defaultCrossfadeSec) << ",\n";
  out << "    \"edgeFadeSec\": " << number(event.edgeFadeSec) << ",\n";
  if (event.cooldownSec > 0) {
    out << "    \"cooldownSec\": " << number(event.cooldownSec) << ",\n";
  }
  out << "    \"segments\": [";
  for (std::size_t index = 0; index < event.segments.size(); index += 1) {
    if (index > 0) out << ',';
    const auto& segment = event.segments[index];
    out << "{\"id\":" << jsonString(segment.id)
        << ",\"name\":" << jsonString(segment.name)
        << ",\"start\":"
        << number(std::max(0.0, fileTime(map, segment.start)))
        << ",\"end\":" << number(std::max(0.0, fileTime(map, segment.end)))
        << ",\"loop\":" << (segment.loop ? "true" : "false") << '}';
  }
  out << "],\n";

  if (!event.fx.empty()) {
    out << "    \"fx\": [\n";
    exporting::writeFxArray(out, event.fx, "      ");
    out << "    ],\n";
  }

  if (!event.groups.empty()) {
    out << "    \"groups\": [\n";
    for (std::size_t index = 0; index < event.groups.size(); index += 1) {
      const auto& group = event.groups[index];
      out << "      {\"id\":" << jsonString(group.id)
          << ",\"name\":" << jsonString(group.name);
      if (group.gainDb != 0) out << ",\"gainDb\":" << number(group.gainDb);
      if (group.pan != 0) out << ",\"pan\":" << number(group.pan);
      if (!group.fx.empty()) {
        out << ",\"fx\":[\n";
        exporting::writeFxArray(out, group.fx, "        ");
        out << "      ]";
      }
      if (!group.extFx.empty()) {
        out << ",\"extensions\":";
        exporting::writeExtensions(out, group.extFx, "      ");
      }
      out << '}';
      if (index + 1 < event.groups.size()) out << ',';
      out << '\n';
    }
    out << "    ],\n";
  }

  if (!event.extFx.empty()) {
    out << "    \"extensions\": ";
    exporting::writeExtensions(out, event.extFx, "    ");
    out << ",\n";
  }

  if (!eventParameters.empty()) {
    out << "    \"parameters\": ";
    exporting::writeParameterArray(out, eventParameters, "    ");
    out << ",\n";
  }

  out << "    \"layers\": [";
  bool first = true;
  for (const auto& layer : event.layers) {
    writeLayer(out, layer, {}, span, first, resolveAudio);
  }
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) {
      writeLayer(out, layer, group.id, span, first, resolveAudio);
    }
  }
  out << "]\n";
  out << "  }]\n";
  out << "}\n";
  return out.str();
}

std::string buildSessionJson(const std::string& bankPath,
                             const std::string& eventId,
                             const std::string& segmentId,
                             bool startPlaying) {
  std::ostringstream out;
  out << "{\n";
  out << "  \"kind\": \"sprout-preview-session\",\n";
  out << "  \"version\": 1,\n";
  out << "  \"bankPath\": " << jsonString(bankPath) << ",\n";
  out << "  \"eventId\": " << jsonString(eventId) << ",\n";
  out << "  \"segmentId\": " << jsonString(segmentId) << ",\n";
  // A unique value per request lets the plugin reload even when the same
  // event is previewed twice within one filesystem timestamp tick.
  out << "  \"requestId\": "
      << std::chrono::system_clock::now().time_since_epoch().count() << ",\n";
  out << "  \"startPlaying\": " << (startPlaying ? "true" : "false") << "\n";
  out << "}\n";
  return out.str();
}

}  // namespace sprout::preview_session

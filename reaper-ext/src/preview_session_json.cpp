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

void writeLayer(std::ostringstream& out, const layout::LayoutLayer& layer,
                const std::string& groupId, bool& first,
                const AudioPathResolver& resolveAudio) {
  if (layer.variations.empty()) return;
  if (!first) out << ',';
  first = false;

  out << "{\"id\":" << jsonString(layer.id)
      << ",\"name\":" << jsonString(layer.name) << ",\"startTime\":0";
  if (!groupId.empty()) {
    out << ",\"groupId\":" << jsonString(groupId);
  }
  if (layer.gainDb != 0) {
    out << ",\"gainDb\":" << number(layer.gainDb);
  }
  if (layer.pan != 0) out << ",\"pan\":" << number(layer.pan);

  if (layer.mode == "audio" && layer.variations.size() == 1) {
    out << ",\"audio\":" << jsonString(resolveAudio(layer.variations.front().audio));
  } else {
    out << ",\"playlist\":{\"mode\":"
        << jsonString(layer.playlistMode.empty() ? "random" : layer.playlistMode)
        << ",\"avoidImmediateRepeat\":"
        << (layer.avoidImmediateRepeat ? "true" : "false");
    if (layer.playlistCooldownSec > 0) {
      out << ",\"cooldownSec\":" << number(layer.playlistCooldownSec);
    }
    out << ",\"items\":[";
    for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
      if (index > 0) out << ',';
      const auto& variation = layer.variations[index];
      out << "{\"id\":" << jsonString(variation.id);
      if (!variation.name.empty()) {
        out << ",\"name\":" << jsonString(variation.name);
      }
      out << ",\"audio\":" << jsonString(resolveAudio(variation.audio))
          << ",\"weight\":" << number(variation.weight);
      if (variation.cooldownSec >= 0) {
        out << ",\"cooldownSec\":" << number(variation.cooldownSec);
      }
      out << '}';
    }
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

  std::ostringstream out;
  out << "{\n";
  out << "  \"schemaVersion\": \"1.0.0\",\n";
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
    writeLayer(out, layer, {}, first, resolveAudio);
  }
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) {
      writeLayer(out, layer, group.id, first, resolveAudio);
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

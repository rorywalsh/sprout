#include "preview_session_json.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

namespace sprout::preview_session {
namespace {

std::string jsonString(const std::string& text) {
  std::ostringstream out;
  out << '"';
  for (const unsigned char character : text) {
    switch (character) {
      case '"':
        out << "\\\"";
        break;
      case '\\':
        out << "\\\\";
        break;
      case '\n':
        out << "\\n";
        break;
      case '\r':
        out << "\\r";
        break;
      case '\t':
        out << "\\t";
        break;
      default:
        if (character < 0x20) {
          out << "\\u" << std::hex << std::setw(4) << std::setfill('0')
              << static_cast<int>(character) << std::dec;
        } else {
          out << static_cast<char>(character);
        }
    }
  }
  out << '"';
  return out.str();
}

std::string jsonNumber(double value) {
  std::ostringstream out;
  out << std::setprecision(15) << value;
  return out.str();
}

/**
 * The preview runtime reads the original audio file, so segment times must be
 * relative to the first sample of that file. Items can start anywhere on the
 * REAPER timeline and can be trimmed with a source offset.
 */
double previewOrigin(const layout::LayoutEvent& event) {
  const auto originFor = [](const layout::LayoutLayer& layer) {
    for (const auto& variation : layer.variations) {
      if (variation.audio.empty()) continue;
      return variation.position - variation.startOffset;
    }
    return std::numeric_limits<double>::quiet_NaN();
  };

  for (const auto& layer : event.layers) {
    const double origin = originFor(layer);
    if (!std::isnan(origin)) return origin;
  }
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) {
      const double origin = originFor(layer);
      if (!std::isnan(origin)) return origin;
    }
  }

  double origin = std::numeric_limits<double>::max();
  for (const auto& segment : event.segments) {
    origin = std::min(origin, segment.start);
  }
  return origin == std::numeric_limits<double>::max() ? 0.0 : origin;
}

double eventDuration(const layout::LayoutEvent& event) {
  if (event.type == "timeline" && !event.segments.empty()) {
    double end = 0;
    for (const auto& segment : event.segments) {
      end = std::max(end, segment.end);
    }
    return std::max(0.0, end - previewOrigin(event));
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
                bool& first, const AudioPathResolver& resolveAudio) {
  if (layer.variations.empty()) return;
  if (!first) out << ',';
  first = false;

  out << "{\"id\":" << jsonString(layer.id)
      << ",\"name\":" << jsonString(layer.name) << ",\"startTime\":0";
  if (layer.gainDb != 0) {
    out << ",\"gainDb\":" << jsonNumber(layer.gainDb);
  }
  if (layer.pan != 0) out << ",\"pan\":" << jsonNumber(layer.pan);

  if (layer.mode == "audio" && layer.variations.size() == 1) {
    out << ",\"audio\":" << jsonString(resolveAudio(layer.variations.front().audio));
  } else {
    out << ",\"playlist\":{\"mode\":"
        << jsonString(layer.playlistMode.empty() ? "random" : layer.playlistMode)
        << ",\"avoidImmediateRepeat\":"
        << (layer.avoidImmediateRepeat ? "true" : "false");
    if (layer.playlistCooldownSec > 0) {
      out << ",\"cooldownSec\":" << jsonNumber(layer.playlistCooldownSec);
    }
    out << ",\"items\":[";
    for (std::size_t index = 0; index < layer.variations.size(); index += 1) {
      if (index > 0) out << ',';
      const auto& variation = layer.variations[index];
      out << "{\"id\":" << jsonString(variation.id)
          << ",\"audio\":" << jsonString(resolveAudio(variation.audio))
          << ",\"weight\":" << jsonNumber(variation.weight);
      if (variation.cooldownSec >= 0) {
        out << ",\"cooldownSec\":" << jsonNumber(variation.cooldownSec);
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
  const double origin = previewOrigin(event);
  std::ostringstream out;
  out << "{\n";
  out << "  \"schemaVersion\": \"1.0.0\",\n";
  out << "  \"bankId\": " << jsonString(bank.id) << ",\n";
  out << "  \"name\": " << jsonString(bank.name) << ",\n";
  out << "  \"events\": [{\n";
  out << "    \"id\": " << jsonString(event.id) << ",\n";
  out << "    \"name\": " << jsonString(event.name) << ",\n";
  out << "    \"type\": " << jsonString(event.type) << ",\n";
  out << "    \"duration\": " << jsonNumber(eventDuration(event)) << ",\n";
  out << "    \"startSegmentId\": "
      << jsonString(event.startSegmentId.empty() && !event.segments.empty()
                        ? event.segments.front().id
                        : event.startSegmentId)
      << ",\n";
  out << "    \"defaultCrossfadeSec\": "
      << jsonNumber(event.defaultCrossfadeSec) << ",\n";
  out << "    \"edgeFadeSec\": " << jsonNumber(event.edgeFadeSec) << ",\n";
  out << "    \"segments\": [";
  for (std::size_t index = 0; index < event.segments.size(); index += 1) {
    if (index > 0) out << ',';
    const auto& segment = event.segments[index];
    out << "{\"id\":" << jsonString(segment.id)
        << ",\"name\":" << jsonString(segment.name)
        << ",\"start\":" << jsonNumber(std::max(0.0, segment.start - origin))
        << ",\"end\":" << jsonNumber(std::max(0.0, segment.end - origin))
        << ",\"loop\":" << (segment.loop ? "true" : "false") << '}';
  }
  out << "],\n";
  out << "    \"layers\": [";
  bool first = true;
  for (const auto& layer : event.layers) {
    writeLayer(out, layer, first, resolveAudio);
  }
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) {
      writeLayer(out, layer, first, resolveAudio);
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

#include "layout/layout.h"

#include <algorithm>
#include <sstream>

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

LayoutLayer layerOf(const TrackSnapshot& track) {
  return {track.name, track.itemCount, track.laneCount, track.fixedLanes};
}

bool isFolder(const TrackSnapshot& track) { return track.folderDelta > 0; }

}  // namespace

ProjectLayout detectLayout(const std::vector<TrackSnapshot>& tracks) {
  ProjectLayout layout;
  const std::vector<int> depths = trackDepths(tracks);
  std::vector<bool> consumed(tracks.size(), false);

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    const TrackSnapshot& track = tracks[index];

    if (!track.bankId.empty() && depths[index] != 0) {
      layout.warnings.push_back("bank \"" + track.name +
                                "\" has a bank id but is not a top-level folder");
    }

    if (depths[index] != 0 || !isFolder(track)) continue;

    // A top-level folder carrying an event id but no bank id is an orphan event;
    // the final scan reports it. Everything else top-level is a bank folder.
    if (!track.eventId.empty() && track.bankId.empty()) continue;

    if (track.bankId.empty()) {
      layout.warnings.push_back("bank folder \"" + track.name +
                                "\" has no bank id; inspect layout only");
    }

    LayoutBank bank;
    bank.id = track.bankId.empty() ? "(no id)" : track.bankId;
    bank.name = track.bankName.empty() ? track.name : track.bankName;
    consumed[index] = true;

    LayoutEvent* event = nullptr;
    LayoutGroup* group = nullptr;
    bool warnedNestedGroup = false;

    std::size_t child = index + 1;
    for (; child < tracks.size() && depths[child] > 0; child += 1) {
      const TrackSnapshot& entry = tracks[child];
      consumed[child] = true;

      if (depths[child] == 1 && isFolder(entry)) {
        event = nullptr;
        group = nullptr;
        warnedNestedGroup = false;

        LayoutEvent parsed;
        parsed.id = entry.eventId.empty() ? "(no id)" : entry.eventId;
        parsed.name = entry.name;
        parsed.type = entry.eventType.empty() ? "action" : entry.eventType;
        if (entry.eventId.empty()) {
          layout.warnings.push_back("event folder \"" + entry.name +
                                    "\" has no event id; inspect layout only");
        }
        if (entry.eventType.empty()) {
          layout.warnings.push_back("event \"" + entry.name +
                                    "\" has no type; treating it as an action event");
        }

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

      if (depths[child] == 2 && isFolder(entry)) {
        LayoutGroup parsed;
        parsed.name = entry.name;
        event->groups.push_back(parsed);
        group = &event->groups.back();
        warnedNestedGroup = false;
        continue;
      }

      if (depths[child] == 2) {
        event->layers.push_back(layerOf(entry));
        group = nullptr;
        continue;
      }

      if (isFolder(entry) && !warnedNestedGroup) {
        layout.warnings.push_back("group \"" + entry.name +
                                  "\" is nested inside another group; layers attach to the outer group");
        warnedNestedGroup = true;
      }

      if (group != nullptr) group->layers.push_back(layerOf(entry));
      else event->layers.push_back(layerOf(entry));
    }

    if (bank.events.empty()) {
      layout.warnings.push_back("bank \"" + bank.name + "\" contains no event folders");
    }

    layout.banks.push_back(bank);
    index = child - 1;
  }

  for (std::size_t index = 0; index < tracks.size(); index += 1) {
    if (!tracks[index].eventId.empty() && !consumed[index]) {
      layout.warnings.push_back("event \"" + tracks[index].name +
                                "\" is not inside a bank folder");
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
      out << "    event \"" << event.name << "\" (" << event.type << ") [" << event.id << "]\n";

      const auto layer = [&out](const LayoutLayer& value, const char* indent) {
        const bool playlist = value.laneCount > 1 || value.fixedLanes > 1;
        out << indent << "layer \"" << value.name << "\": ";
        if (playlist) {
          out << "playlist, " << value.laneCount << " lane(s)\n";
        } else {
          out << "items, " << value.itemCount << " item(s)\n";
        }
      };

      for (const auto& value : event.layers) layer(value, "      ");

      for (const auto& group : event.groups) {
        out << "      group \"" << group.name << "\"\n";
        for (const auto& value : group.layers) layer(value, "        ");
      }
    }
  }

  if (!layout.warnings.empty()) {
    out << "  warnings:\n";
    for (const auto& warning : layout.warnings) out << "    - " << warning << "\n";
  }

  return out.str();
}

}  // namespace sprout::layout

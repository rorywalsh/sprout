#include "web_actions.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "authoring.h"
#include "export_reaper.h"
#include "layout/layout.h"
#include "metadata/metadata.h"
#include "parameters/targets.h"
#include "providers/provider_catalog.h"
#include "reaper_api.h"
#include "reaper_layout.h"
#include "sprout_palette.h"

namespace sprout::web_actions {
namespace {

std::string trackString(MediaTrack* track, const char* key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  std::vector<char> buffer(131072, '\0');
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer.data(), false)) {
    return {};
  }
  return std::string(buffer.data());
}

void setTrackString(MediaTrack* track, const char* key,
                    const std::string& value) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaTrackInfo_String(track, fullKey.c_str(),
                              const_cast<char*>(value.c_str()), true);
}

int trackIndexOf(MediaTrack* track) {
  const int count = CountTracks(nullptr);
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == track) return index;
  }
  return -1;
}

void setItemString(MediaItem* item, const char* key, const std::string& value) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaItemInfo_String(item, fullKey.c_str(),
                             const_cast<char*>(value.c_str()), true);
}

std::string formatNumber(double value) {
  std::ostringstream out;
  out << value;
  return out.str();
}

void setItemGainDb(MediaItem* item, double gainDb) {
  if (item == nullptr || SetMediaItemInfo_Value == nullptr) return;
  SetMediaItemInfo_Value(item, "D_VOL", std::pow(10.0, gainDb / 20.0));
}

struct VariationEdit {
  double weight = 1;
  double gainDb = 0;
  std::string group;
};

bool validGroupName(const std::string& value) {
  if (value.empty() || value.size() > 64) return false;
  if (std::isalnum(static_cast<unsigned char>(value.front())) == 0) return false;
  for (const unsigned char c : value) {
    if (std::isalnum(c) == 0 && c != '.' && c != '_' && c != '-') return false;
  }
  return true;
}

struct LayerRef {
  const layout::LayoutLayer* layer = nullptr;
  std::string eventName;
};

bool findLayer(const layout::ProjectLayout& project, MediaTrack* track,
               LayerRef& ref) {
  const int index = trackIndexOf(track);
  if (index < 0) return false;

  for (const auto& bank : project.banks) {
    for (const auto& event : bank.events) {
      for (const auto& layer : event.layers) {
        if (layer.trackIndex != index) continue;
        ref.layer = &layer;
        ref.eventName = event.name;
        return true;
      }
      for (const auto& group : event.groups) {
        for (const auto& layer : group.layers) {
          if (layer.trackIndex != index) continue;
          ref.layer = &layer;
          ref.eventName = event.name;
          return true;
        }
      }
    }
  }
  return false;
}

struct HostContext {
  layout::ProjectLayout layout;
  const layout::LayoutBank* bank = nullptr;
  const layout::LayoutEvent* event = nullptr;
  const layout::LayoutGroup* group = nullptr;
  MediaTrack* host = nullptr;
};

bool findContext(MediaTrack* track, HostContext& context) {
  if (track == nullptr || GetParentTrack == nullptr) return false;
  context.layout = detectReaperLayout();

  // Walk from the selected track up through the folder hierarchy. This lets a
  // layer or take track resolve to its owning group/event.
  std::vector<int> ancestors;
  MediaTrack* candidate = track;
  for (int depth = 0; candidate != nullptr && depth < 64; depth += 1) {
    const int index = trackIndexOf(candidate);
    if (index >= 0) ancestors.push_back(index);
    candidate = GetParentTrack(candidate);
  }
  if (ancestors.empty()) return false;

  const auto findTrack = [&ancestors](int trackIndex) -> MediaTrack* {
    for (const int index : ancestors) {
      if (index != trackIndex) continue;
      return CountTracks != nullptr && GetTrack != nullptr
                 ? GetTrack(nullptr, index)
                 : nullptr;
    }
    return nullptr;
  };

  for (const auto& bank : context.layout.banks) {
    if (bank.trackIndex >= 0 && findTrack(bank.trackIndex) != nullptr) {
      context.bank = &bank;
    }
    for (const auto& event : bank.events) {
      if (event.trackIndex >= 0 && findTrack(event.trackIndex) != nullptr) {
        context.bank = &bank;
        context.event = &event;
        context.host = findTrack(event.trackIndex);
      }
      for (const auto& group : event.groups) {
        if (group.trackIndex >= 0 && findTrack(group.trackIndex) != nullptr) {
          context.bank = &bank;
          context.event = &event;
          context.group = &group;
          context.host = findTrack(group.trackIndex);
        }
      }
    }
  }

  if (context.host != nullptr) return true;

  // Fall back to a bank folder if that is what was selected/ancestry.
  for (const auto& bank : context.layout.banks) {
    if (bank.trackIndex >= 0 && findTrack(bank.trackIndex) != nullptr) {
      context.bank = &bank;
      context.host = findTrack(bank.trackIndex);
      return true;
    }
  }
  return false;
}

std::string contextLabel(const HostContext& context) {
  if (context.group != nullptr) return "Group \"" + context.group->name + "\"";
  if (context.event != nullptr) {
    const std::string type =
        context.event->type.empty() ? "unknown" : context.event->type;
    return "Event \"" + context.event->name + "\" (" + type + ")";
  }
  if (context.bank != nullptr) return "Bank \"" + context.bank->name + "\"";
  return {};
}

struct SavedFocusState {
  std::string guid;
  int compact = -1;
  int mixerCollapsed = 0;
  double mute = 0;
  double showInMix = 1;
  double color = 0;
};

std::vector<SavedFocusState> g_savedFocus;
bool g_focusActive = false;

void focusTrace(const std::string& text) {
  std::ofstream stream("/tmp/sprout-focus.log", std::ios::app);
  stream << text << '\n';
}

std::string trackGuidString(MediaTrack* track) {
  if (track == nullptr || GetTrackGUID == nullptr || guidToString == nullptr) {
    return {};
  }
  const GUID* guid = GetTrackGUID(track);
  if (guid == nullptr) return {};
  char buffer[64] = {};
  guidToString(guid, buffer);
  return std::string(buffer);
}

std::string trackDisplayName(MediaTrack* track) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[512] = {};
  if (!GetSetMediaTrackInfo_String(track, "P_NAME", buffer, false)) return {};
  return std::string(buffer);
}

bool isPreviewPlayerTrack(MediaTrack* track) {
  std::string name = trackDisplayName(track);
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return name.find("sprout player") != std::string::npos ||
         name.find("sprout preview") != std::string::npos;
}

bool isFolderTrack(int index) {
  if (GetTrack == nullptr || GetMediaTrackInfo_Value == nullptr) return false;
  MediaTrack* track = GetTrack(nullptr, index);
  return track != nullptr &&
         GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH") > 0;
}

void setCompact(int index, int value) {
  if (GetTrack == nullptr || SetMediaTrackInfo_Value == nullptr) return;
  MediaTrack* track = GetTrack(nullptr, index);
  if (track == nullptr) return;
  SetMediaTrackInfo_Value(track, "I_FOLDERCOMPACT", value);
}

int mixerCollapsed(MediaTrack* track) {
  if (track == nullptr || GetTrackStateChunk == nullptr) return 0;
  std::vector<char> buffer(131072, '\0');
  if (!GetTrackStateChunk(track, buffer.data(),
                          static_cast<int>(buffer.size()), false)) {
    return 0;
  }
  const std::string chunk(buffer.data());
  const std::size_t pos = chunk.find("BUSCOMP ");
  if (pos == std::string::npos) return 0;
  const std::size_t lineEnd = chunk.find('\n', pos);
  std::istringstream line(chunk.substr(pos, lineEnd - pos));
  std::string tag;
  int values[5] = {0, 0, 0, 0, 0};
  int count = 0;
  line >> tag;
  while (count < 5 && (line >> values[count])) count += 1;
  return count >= 2 ? values[1] : 0;
}

bool setMixerCollapsed(MediaTrack* track, bool collapsed) {
  if (track == nullptr || GetTrackStateChunk == nullptr ||
      SetTrackStateChunk == nullptr) {
    return false;
  }
  std::vector<char> buffer(131072, '\0');
  if (!GetTrackStateChunk(track, buffer.data(),
                          static_cast<int>(buffer.size()), false)) {
    return false;
  }
  std::string chunk(buffer.data());
  const std::size_t pos = chunk.find("BUSCOMP ");
  if (pos == std::string::npos) return false;
  const std::size_t lineEnd = chunk.find('\n', pos);
  std::istringstream line(chunk.substr(pos, lineEnd - pos));
  std::string tag;
  int values[5] = {0, 0, 0, 0, 0};
  int count = 0;
  line >> tag;
  while (count < 5 && (line >> values[count])) count += 1;
  if (count < 2) return false;
  values[1] = collapsed ? 1 : 0;
  std::ostringstream replacement;
  replacement << "BUSCOMP";
  for (int valueIndex = 0; valueIndex < count; valueIndex += 1) {
    replacement << ' ' << values[valueIndex];
  }
  chunk.replace(pos, lineEnd - pos, replacement.str());
  return SetTrackStateChunk(track, chunk.c_str(), false);
}

int chunkShowInMixer(MediaTrack* track) {
  if (track == nullptr || GetTrackStateChunk == nullptr) return 1;
  std::vector<char> buffer(131072, '\0');
  if (!GetTrackStateChunk(track, buffer.data(),
                          static_cast<int>(buffer.size()), false)) {
    return 1;
  }
  const std::string chunk(buffer.data());
  const std::size_t pos = chunk.find("SHOWINMIX ");
  if (pos == std::string::npos) return 1;
  const std::size_t lineEnd = chunk.find('\n', pos);
  std::istringstream line(chunk.substr(pos, lineEnd - pos));
  std::string tag;
  int value = 1;
  line >> tag >> value;
  return value;
}

bool setShowInMixer(MediaTrack* track, bool show) {
  if (track == nullptr || GetTrackStateChunk == nullptr ||
      SetTrackStateChunk == nullptr) {
    return false;
  }
  std::vector<char> buffer(131072, '\0');
  if (!GetTrackStateChunk(track, buffer.data(),
                          static_cast<int>(buffer.size()), false)) {
    return false;
  }
  std::string chunk(buffer.data());
  const std::size_t pos = chunk.find("SHOWINMIX ");
  if (pos == std::string::npos) return false;
  const std::size_t lineEnd = chunk.find('\n', pos);
  std::string line = chunk.substr(pos, lineEnd - pos);
  const std::size_t firstSpace = line.find(' ');
  if (firstSpace == std::string::npos) return false;
  const std::size_t secondSpace = line.find(' ', firstSpace + 1);
  const std::string replacement =
      "SHOWINMIX " + std::string(show ? "1" : "0") +
      (secondSpace == std::string::npos ? "" : line.substr(secondSpace));
  chunk.replace(pos, line.size(), replacement);
  return SetTrackStateChunk(track, chunk.c_str(), false);
}

void saveFocusStates() {
  g_savedFocus.clear();
  const int count = CountTracks(nullptr);
  int visible = 0;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;
    SavedFocusState state;
    state.guid = trackGuidString(track);
    if (state.guid.empty()) continue;
    state.compact =
        isFolderTrack(index)
            ? static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERCOMPACT"))
            : -1;
    state.mute = GetMediaTrackInfo_Value(track, "B_MUTE");
    state.showInMix = chunkShowInMixer(track);
    state.mixerCollapsed = mixerCollapsed(track);
    state.color = GetMediaTrackInfo_Value(track, "I_CUSTOMCOLOR");
    if (state.showInMix > 0.5) visible += 1;
    g_savedFocus.push_back(std::move(state));
  }
  focusTrace("save count=" + std::to_string(g_savedFocus.size()) +
             " visible=" + std::to_string(visible));
}

void restoreFocusStates() {
  const int count = CountTracks(nullptr);
  int matched = 0;
  for (const SavedFocusState& state : g_savedFocus) {
    for (int index = 0; index < count; index += 1) {
      MediaTrack* track = GetTrack(nullptr, index);
      if (track == nullptr || trackGuidString(track) != state.guid) continue;
      if (state.compact >= 0) {
        SetMediaTrackInfo_Value(track, "I_FOLDERCOMPACT", state.compact);
      }
      SetMediaTrackInfo_Value(track, "B_MUTE", state.mute);
      setShowInMixer(track, state.showInMix > 0.5);
      SetMediaTrackInfo_Value(track, "B_SHOWINMIXER", state.showInMix);
      setMixerCollapsed(track, state.mixerCollapsed != 0);
      if (SetTrackColor != nullptr) {
        SetTrackColor(track, static_cast<int>(state.color));
      }
      matched += 1;
      break;
    }
  }
  focusTrace("restore saved=" + std::to_string(g_savedFocus.size()) +
             " matched=" + std::to_string(matched) +
             " count=" + std::to_string(count));
  g_savedFocus.clear();
  if (TrackList_AdjustWindows != nullptr) TrackList_AdjustWindows(true);
}

std::vector<int> trackDepths(int count) {
  std::vector<int> depths(static_cast<std::size_t>(count), 0);
  int depth = 0;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;
    depths[static_cast<std::size_t>(index)] = depth;
    depth += static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
    if (depth < 0) depth = 0;
  }
  return depths;
}

int subtreeEnd(const std::vector<int>& depths, int start) {
  if (start < 0 || start >= static_cast<int>(depths.size())) return start;
  const int depth = depths[static_cast<std::size_t>(start)];
  int end = start;
  for (std::size_t index = static_cast<std::size_t>(start + 1);
       index < depths.size(); index += 1) {
    if (depths[index] <= depth) break;
    end = static_cast<int>(index);
  }
  return end;
}

choc::value::Value eventListValue(const layout::ProjectLayout& project,
                                  int currentTrackIndex) {
  auto events = choc::value::createEmptyArray();
  for (const auto& bank : project.banks) {
    for (const auto& event : bank.events) {
      auto layers = choc::value::createEmptyArray();
      for (const auto& layer : event.layers) {
        layers.addArrayElement(choc::value::createObject(
            {}, "id", layer.id, "name", layer.name, "mode", layer.mode,
            "trackIndex", layer.trackIndex, "group", ""));
      }
      for (const auto& group : event.groups) {
        for (const auto& layer : group.layers) {
          layers.addArrayElement(choc::value::createObject(
              {}, "id", layer.id, "name", layer.name, "mode", layer.mode,
              "trackIndex", layer.trackIndex, "group", group.name));
        }
      }
      events.addArrayElement(choc::value::createObject(
          {}, "bank", bank.name, "bankId", bank.id, "id", event.id, "name",
          event.name, "type", event.type, "trackIndex", event.trackIndex,
          "current", event.trackIndex == currentTrackIndex, "layers",
          std::move(layers)));
    }
  }
  return choc::value::createObject({}, "ok", true, "events",
                                   std::move(events), "currentTrackIndex",
                                   currentTrackIndex, "focused", g_focusActive);
}

std::vector<parameters::InstanceOption> buildTargets(
    const HostContext& context, const providers::Catalog& catalog) {
  std::vector<parameters::InstanceOption> options;
  if (context.event != nullptr) {
    options = parameters::eventInstances(*context.event, catalog);
  } else if (context.bank != nullptr) {
    options = parameters::bankInstances(*context.bank);
  }

  // Keep unsupported targets in the list so the editor can show why a
  // processor cannot be exposed instead of silently hiding it.
  const exporter::ValidationTarget profile =
      exporter::currentValidationTarget();
  for (auto& option : options) {
    if (option.kind == parameters::InstanceKind::StandardFx) {
      option.supported =
          exporter::standardFxSupported(profile, option.fxType);
    } else if (option.kind == parameters::InstanceKind::ProviderFx) {
      const providers::Provider* provider = catalog.find(option.providerId);
      option.providerMissing = provider == nullptr;
      option.providerUnavailable =
          provider != nullptr && !provider->platformBinary;
      option.supported = provider != nullptr && provider->platformBinary &&
                         exporter::providerSupported(profile, *provider);
    }
  }
  return options;
}

std::string describeTarget(const metadata::ParameterTarget& target) {
  std::ostringstream out;
  out << target.scope;
  if (!target.groupId.empty()) out << " " << target.groupId;
  if (!target.layerId.empty()) out << " " << target.layerId;
  if (!target.fxId.empty()) out << " " << target.fxId.substr(0, 8);
  if (!target.property.empty()) out << " / " << target.property;
  if (!target.providerParam.empty()) out << " / " << target.providerParam;
  return out.str();
}

bool sameTarget(const parameters::InstanceOption& option,
                const metadata::ParameterTarget& target) {
  if (option.scope != target.scope) return false;
  if (target.scope == "fx") {
    if (option.fxId != target.fxId) return false;
    const std::string groupId =
        target.groupId.empty() ? "master" : target.groupId;
    return option.groupId == groupId;
  }
  if (target.scope == "layer") return option.layerId == target.layerId;
  if (target.scope == "group") return option.groupId == target.groupId;
  return true;
}

int targetIndexFor(const std::vector<parameters::InstanceOption>& targets,
                   const metadata::ParameterTarget& target) {
  for (std::size_t index = 0; index < targets.size(); index += 1) {
    if (sameTarget(targets[index], target)) return static_cast<int>(index);
  }
  return -1;
}

int bindingIndexFor(const std::vector<parameters::InstanceOption>& targets,
                    int targetIndex, const providers::Catalog& catalog,
                    const metadata::ParameterTarget& target) {
  if (targetIndex < 0 || targetIndex >= static_cast<int>(targets.size())) {
    return -1;
  }
  const auto& option = targets[static_cast<std::size_t>(targetIndex)];
  if (option.kind == parameters::InstanceKind::ProviderFx) {
    const providers::Provider* provider = catalog.find(option.providerId);
    if (provider == nullptr) return -1;
    for (std::size_t index = 0; index < provider->parameters.size(); index += 1) {
      if (provider->parameters[index].id == target.providerParam) {
        return static_cast<int>(index);
      }
    }
    return -1;
  }
  const auto properties = parameters::propertiesFor(option);
  for (std::size_t index = 0; index < properties.size(); index += 1) {
    if (properties[index].name == target.property) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

choc::value::Value errorState(const std::string& error) {
  return choc::value::createObject({}, "ok", false, "error", error);
}

choc::value::Value bindingValue(const std::string& id, const std::string& label,
                                double min, double max, double defaultValue) {
  return choc::value::createObject({}, "id", id, "label", label, "min", min,
                                   "max", max, "default", defaultValue);
}

std::vector<std::string> standardFxTypeNames() {
  return {"gain",     "lowpass",   "highpass", "bandpass", "peaking",
          "lowshelf", "highshelf", "compressor", "delay"};
}

std::string providerVendor(const std::string& provider) {
  std::string vendor;
  for (const char character : provider) {
    if (character == '.' || character == '-') break;
    if ((character >= 'a' && character <= 'z') ||
        (character >= '0' && character <= '9') || character == '_') {
      vendor.push_back(character);
    }
  }
  if (vendor.empty() || !(vendor.front() >= 'a' && vendor.front() <= 'z')) {
    return {};
  }
  return vendor;
}

std::string trimmed(const std::string& value) {
  const std::size_t first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const std::size_t last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

choc::value::Value stringArray(const std::vector<std::string>& values) {
  auto array = choc::value::createEmptyArray();
  for (const auto& value : values) {
    array.addArrayElement(choc::value::Value(value));
  }
  return array;
}

choc::value::Value capabilityProviders(
    const std::vector<providers::CapabilityProvider>& values) {
  auto array = choc::value::createEmptyArray();
  for (const auto& value : values) {
    array.addArrayElement(choc::value::createObject(
        {}, "id", value.id, "version", value.version, "hash", value.hash));
  }
  return array;
}

std::string profileLabel(const exporter::ValidationTarget& profile) {
  if (!profile.configured) return {};
  if (profile.loaded && !profile.capabilities.name.empty()) {
    return profile.capabilities.name;
  }
  return "runtime profile";
}

}  // namespace

choc::value::Value contextState(MediaTrack* track) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select a track inside a Sprout bank.");
  }
  return choc::value::createObject({}, "ok", true, "context",
                                   contextLabel(context));
}

choc::value::Value eventListState(MediaTrack* track) {
  const layout::ProjectLayout project = detectReaperLayout();
  HostContext context;
  const int current =
      findContext(track, context) && context.event != nullptr
          ? context.event->trackIndex
          : -1;
  return eventListValue(project, current);
}

choc::value::Value focusEvent(MediaTrack* track,
                              const choc::value::ValueView& payload) {
  (void)track;
  if (!payload.isObject()) return errorState("Invalid event payload.");
  const int trackIndex = payload["trackIndex"].getWithDefault<int>(-1);
  if (trackIndex < 0) return errorState("Missing event track index.");

  const layout::ProjectLayout project = detectReaperLayout();
  const layout::LayoutBank* bank = nullptr;
  const layout::LayoutEvent* event = nullptr;
  for (const auto& candidate : project.banks) {
    for (const auto& candidateEvent : candidate.events) {
      if (candidateEvent.trackIndex != trackIndex) continue;
      bank = &candidate;
      event = &candidateEvent;
      break;
    }
    if (event != nullptr) break;
  }
  if (event == nullptr) return errorState("The selected event no longer exists.");

  const int count = CountTracks(nullptr);
  if (!g_focusActive) {
    saveFocusStates();
  }

  for (int index = 0; index < count; index += 1) {
    if (isFolderTrack(index)) setCompact(index, 2);
  }
  if (bank != nullptr && bank->trackIndex >= 0) {
    setCompact(bank->trackIndex, 0);
  }
  if (event->trackIndex >= 0) setCompact(event->trackIndex, 0);
  for (const auto& group : event->groups) {
    if (group.trackIndex >= 0) setCompact(group.trackIndex, 0);
  }

  // Mute every track outside the selected event, including other banks and
  // preview-player tracks, so timeline playback auditions only this event.
  const std::vector<int> depths = trackDepths(count);
  const int first = event->trackIndex;
  const int last = subtreeEnd(depths, first);
  const palette::TrackColours colours = palette::trackColours();
  const int dimColor =
      ColorToNative != nullptr
          ? (ColorToNative(colours.dim.r, colours.dim.g, colours.dim.b) |
             0x1000000)
          : 0;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* candidate = GetTrack(nullptr, index);
    if (candidate == nullptr) continue;
    const bool selected =
        (index >= first && index <= last) ||
        (bank != nullptr && index == bank->trackIndex);
    SetMediaTrackInfo_Value(candidate, "B_MUTE", selected ? 0.0 : 1.0);
    const bool show = selected || isPreviewPlayerTrack(candidate);
    SetMediaTrackInfo_Value(candidate, "B_SHOWINMIXER", show ? 1.0 : 0.0);
    setShowInMixer(candidate, show);
    if (SetTrackColor != nullptr) {
      palette::Rgb colour = colours.layer;
      if (bank != nullptr && index == bank->trackIndex) {
        colour = colours.bank;
      } else if (index == event->trackIndex) {
        colour = colours.event;
      }
      SetTrackColor(candidate,
                    selected ? (ColorToNative(colour.r, colour.g, colour.b) |
                               0x1000000)
                             : dimColor);
    }
  }

  if (bank != nullptr && bank->trackIndex >= 0) {
    MediaTrack* bankTrack = GetTrack(nullptr, bank->trackIndex);
    if (bankTrack != nullptr) setMixerCollapsed(bankTrack, false);
  }
  if (event->trackIndex >= 0) {
    MediaTrack* eventTrack = GetTrack(nullptr, event->trackIndex);
    if (eventTrack != nullptr) setMixerCollapsed(eventTrack, false);
  }
  for (const auto& group : event->groups) {
    MediaTrack* groupTrack =
        group.trackIndex >= 0 ? GetTrack(nullptr, group.trackIndex) : nullptr;
    if (groupTrack != nullptr) setMixerCollapsed(groupTrack, false);
  }

  int collapsedNow = 0;
  int visibleNow = 0;
  for (int index = 0; index < count; index += 1) {
    MediaTrack* candidate = GetTrack(nullptr, index);
    if (candidate == nullptr) continue;
    if (mixerCollapsed(candidate) != 0) collapsedNow += 1;
    if (chunkShowInMixer(candidate) != 0) visibleNow += 1;
  }
  focusTrace("focus event=\"" + event->name + "\" first=" +
             std::to_string(first) + " last=" + std::to_string(last) +
             " count=" + std::to_string(count) +
             " visible=" + std::to_string(visibleNow) +
             " collapsed=" + std::to_string(collapsedNow) + " saved=" +
             std::to_string(g_savedFocus.size()));
  if (TrackList_AdjustWindows != nullptr) TrackList_AdjustWindows(true);

  MediaTrack* host =
      event->trackIndex >= 0 ? GetTrack(nullptr, event->trackIndex) : nullptr;
  // Scroll to the first child track rather than the event folder so the first
  // lane/layer is at the top of the arrange view instead of below the fold.
  MediaTrack* scrollTarget = host;
  if (event->trackIndex >= 0) {
    for (int index = first + 1; index <= last; index += 1) {
      if (depths[static_cast<std::size_t>(index)] <=
          depths[static_cast<std::size_t>(first)]) {
        continue;
      }
      scrollTarget = GetTrack(nullptr, index);
      break;
    }
  }
  if (scrollTarget != nullptr) SetOnlyTrackSelected(scrollTarget);
  if (Main_OnCommand != nullptr) {
    Main_OnCommand(40914, 0);  // first selected becomes last touched
    Main_OnCommand(40913, 0);  // scroll selected tracks into view
  }
  // 40913 can centre the target, leaving dead space above it (positive TCPY)
  // or clip it above the view (negative TCPY). Scroll by the measured offset so
  // the first child track sits at the top; this also reveals later layers such
  // as the Street Bed.
  //
  // CSurf_OnScroll takes 8-pixel vertical steps, not pixels: the host adds
  // ydir * 8 to the view offset. Passing the TCP offset directly overshoots by
  // 8x, which is what made the view bounce between edges instead of settling.
  if (CSurf_OnScroll != nullptr && scrollTarget != nullptr) {
    constexpr int kStepPixels = 8;
    for (int attempt = 0; attempt < 4; attempt += 1) {
      const int y = static_cast<int>(
          GetMediaTrackInfo_Value(scrollTarget, "I_TCPY"));
      if (std::abs(y) < kStepPixels / 2) break;
      // Round to the nearest step so the last move does not give the offset
      // back on the following pass.
      const int steps = y >= 0 ? (y + kStepPixels / 2) / kStepPixels
                               : (y - kStepPixels / 2) / kStepPixels;
      CSurf_OnScroll(0, steps);
      const int after = static_cast<int>(
          GetMediaTrackInfo_Value(scrollTarget, "I_TCPY"));
      if (after == y) break;  // Clamped against the top or bottom edge.
    }
  }

  g_focusActive = true;
  return eventListValue(project, event->trackIndex);
}

choc::value::Value focusLayer(MediaTrack* track,
                              const choc::value::ValueView& payload) {
  (void)track;
  if (!payload.isObject()) return errorState("Invalid layer payload.");
  const int trackIndex = payload["trackIndex"].getWithDefault<int>(-1);
  if (trackIndex < 0) return errorState("Missing layer track index.");

  const layout::ProjectLayout project = detectReaperLayout();
  const layout::LayoutEvent* event = nullptr;
  bool found = false;
  for (const auto& bank : project.banks) {
    for (const auto& candidateEvent : bank.events) {
      for (const auto& layer : candidateEvent.layers) {
        if (layer.trackIndex == trackIndex) {
          found = true;
          event = &candidateEvent;
          break;
        }
      }
      if (found) break;
      for (const auto& group : candidateEvent.groups) {
        for (const auto& layer : group.layers) {
          if (layer.trackIndex == trackIndex) {
            found = true;
            event = &candidateEvent;
            break;
          }
        }
        if (found) break;
      }
      if (found) break;
    }
    if (found) break;
  }
  if (!found || event == nullptr) {
    return errorState("The selected layer no longer exists.");
  }

  MediaTrack* host =
      trackIndex >= 0 ? GetTrack(nullptr, trackIndex) : nullptr;
  if (host == nullptr) {
    return errorState("The selected layer track no longer exists.");
  }
  if (SetOnlyTrackSelected != nullptr) SetOnlyTrackSelected(host);
  if (Main_OnCommand != nullptr) {
    Main_OnCommand(40914, 0);  // first selected becomes last touched
    Main_OnCommand(40913, 0);  // scroll selected tracks into view
  }
  return eventListValue(project, event->trackIndex);
}

choc::value::Value showAllEvents(MediaTrack* track) {
  restoreFocusStates();
  // Leaving focus mode always exposes every strip and expands every folder, so
  // each event is reachable in the track panel instead of staying hidden inside
  // a bank/event folder that was collapsed when focus mode began.
  const int count = CountTracks(nullptr);
  for (int index = 0; index < count; index += 1) {
    MediaTrack* candidate = GetTrack(nullptr, index);
    if (candidate == nullptr) continue;
    setShowInMixer(candidate, true);
    SetMediaTrackInfo_Value(candidate, "B_SHOWINMIXER", 1.0);
    if (isFolderTrack(index)) {
      setCompact(index, 0);
      setMixerCollapsed(candidate, false);
    }
  }
  if (TrackList_AdjustWindows != nullptr) TrackList_AdjustWindows(true);
  g_focusActive = false;
  return eventListState(track);
}

choc::value::Value parametersState(MediaTrack* track) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState(
        "Select a bank, event or group folder track to edit runtime parameters.");
  }

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const auto targets = buildTargets(context, catalog);

  auto targetArray = choc::value::createEmptyArray();
  for (std::size_t index = 0; index < targets.size(); index += 1) {
    const auto& target = targets[index];
    auto bindings = choc::value::createEmptyArray();
    if (target.kind == parameters::InstanceKind::ProviderFx) {
      const providers::Provider* provider = catalog.find(target.providerId);
      if (provider != nullptr) {
        for (const auto& parameter : provider->parameters) {
          bindings.addArrayElement(bindingValue(parameter.id, parameter.label,
                                                0, 1, parameter.defaultValue));
        }
      }
    } else {
      for (const auto& property : parameters::propertiesFor(target)) {
        bindings.addArrayElement(bindingValue(property.name, property.name,
                                              property.min, property.max,
                                              property.defaultValue));
      }
    }

    const std::string label =
        target.supported ? target.label : target.label + " [not in target]";
    targetArray.addArrayElement(choc::value::createObject(
        {}, "index", static_cast<int>(index), "label", label,
        "supported", target.supported, "scope", target.scope,
        "groupId", target.groupId, "fxId", target.fxId,
        "bindings", std::move(bindings)));
  }

  const exporter::ValidationTarget profile =
      exporter::currentValidationTarget();
  auto typeArray = choc::value::createEmptyArray();
  for (const auto& type : standardFxTypeNames()) {
    typeArray.addArrayElement(choc::value::createObject(
        {}, "type", type, "label", type, "supported",
        exporter::standardFxSupported(profile, type)));
  }

  std::vector<metadata::ParameterSpec> parameters;
  std::vector<metadata::Issue> issues;
  metadata::parseParameters(trackString(context.host, metadata::kParamsKey),
                            parameters, issues);
  if (!issues.empty()) return errorState(issues.front().message);

  auto parameterArray = choc::value::createEmptyArray();
  for (const auto& parameter : parameters) {
    const int targetIndex =
        parameter.hasTarget ? targetIndexFor(targets, parameter.target) : -1;
    const int bindingIndex =
        parameter.hasTarget
            ? bindingIndexFor(targets, targetIndex, catalog, parameter.target)
            : -1;
    parameterArray.addArrayElement(choc::value::createObject(
        {}, "id", parameter.id, "name", parameter.name, "label",
        parameter.label.empty() ? parameter.name : parameter.label,
        "min", parameter.min, "max", parameter.max, "default",
        parameter.defaultValue, "target",
        parameter.hasTarget ? describeTarget(parameter.target) : "no target",
        "targetIndex", targetIndex, "bindingIndex", bindingIndex));
  }

  return choc::value::createObject(
      {}, "ok", true, "context", contextLabel(context), "profile",
      profileLabel(profile), "targets", std::move(targetArray), "fxTypes",
      std::move(typeArray), "parameters", std::move(parameterArray));
}

choc::value::Value standardFxState(MediaTrack* track) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select an event or group folder track.");
  }
  if (context.event == nullptr) {
    return errorState("Standard FX live on an event or group folder, not a bank.");
  }

  std::vector<metadata::FxSpec> chain;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseFxChain(trackString(context.host, metadata::kFxKey), chain,
                              issues)) {
    return errorState(issues.empty() ? "Existing standard FX chain is invalid."
                                     : issues.front().message);
  }
  const exporter::ValidationTarget profile =
      exporter::currentValidationTarget();
  auto typeArray = choc::value::createEmptyArray();
  for (const auto& type : standardFxTypeNames()) {
    typeArray.addArrayElement(choc::value::createObject(
        {}, "type", type, "label", type, "supported",
        exporter::standardFxSupported(profile, type)));
  }

  const std::string ownerGroupId =
      context.group != nullptr ? context.group->id : "master";

  auto fxArray = choc::value::createEmptyArray();
  for (const auto& processor : chain) {
    parameters::InstanceOption option;
    option.kind = parameters::InstanceKind::StandardFx;
    option.fxType = processor.type;
    auto parameterArray = choc::value::createEmptyArray();
    for (const auto& property : parameters::propertiesFor(option)) {
      const auto existing = processor.params.find(property.name);
      const double value = existing == processor.params.end()
                               ? property.defaultValue
                               : existing->second;
      parameterArray.addArrayElement(choc::value::createObject(
          {}, "name", property.name, "value", value, "min", property.min,
          "max", property.max, "default", property.defaultValue));
    }
    fxArray.addArrayElement(choc::value::createObject(
        {}, "id", processor.id, "type", processor.type, "bypass",
        processor.bypass, "supported",
        exporter::standardFxSupported(profile, processor.type), "groupId",
        ownerGroupId, "params", std::move(parameterArray)));
  }

  return choc::value::createObject(
      {}, "ok", true, "context", contextLabel(context), "profile",
      profileLabel(profile), "types", std::move(typeArray), "fx",
      std::move(fxArray));
}

choc::value::Value providerFxState(MediaTrack* track) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select an event or group folder track.");
  }
  if (context.event == nullptr) {
    return errorState("Provider FX live on an event or group folder, not a bank.");
  }

  std::vector<metadata::ExtFxSpec> chain;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseExtFxChain(trackString(context.host, metadata::kExtFxKey),
                                 chain, issues)) {
    return errorState(issues.empty() ? "Existing provider FX chain is invalid."
                                     : issues.front().message);
  }

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const exporter::ValidationTarget profile =
      exporter::currentValidationTarget();
  const std::string ownerGroupId =
      context.group != nullptr ? context.group->id : "master";

  auto providerArray = choc::value::createEmptyArray();
  for (const auto& entry : catalog.providers) {
    const providers::Provider& provider = entry.second;
    if (provider.kind != "effect") continue;
    auto parameterArray = choc::value::createEmptyArray();
    for (const auto& parameter : provider.parameters) {
      parameterArray.addArrayElement(choc::value::createObject(
          {}, "id", parameter.id, "label", parameter.label, "default",
          parameter.defaultValue));
    }
    providerArray.addArrayElement(choc::value::createObject(
        {}, "id", provider.id, "name", provider.name, "kind", provider.kind,
        "version", provider.version, "abiVersion", provider.abiVersion,
        "platformBinary", provider.platformBinary, "supported",
        provider.platformBinary && exporter::providerSupported(profile, provider),
        "parameters", std::move(parameterArray)));
  }

  auto fxArray = choc::value::createEmptyArray();
  for (const auto& processor : chain) {
    const providers::Provider* provider = catalog.find(processor.provider);
    const bool missing = provider == nullptr;
    const bool unavailable = provider != nullptr && !provider->platformBinary;
    const bool supported =
        provider != nullptr && provider->platformBinary &&
        exporter::providerSupported(profile, *provider);

    auto parameterArray = choc::value::createEmptyArray();
    std::set<std::string> seen;
    for (const auto& entry : processor.params) {
      const providers::Parameter* declared = nullptr;
      if (provider != nullptr) {
        for (const auto& parameter : provider->parameters) {
          if (parameter.id == entry.first) {
            declared = &parameter;
            break;
          }
        }
      }
      parameterArray.addArrayElement(choc::value::createObject(
          {}, "name", entry.first, "label",
          declared != nullptr ? declared->label : entry.first, "value",
          entry.second, "default",
          declared != nullptr ? declared->defaultValue : entry.second, "min", 0.0,
          "max", 1.0));
      seen.insert(entry.first);
    }
    if (provider != nullptr) {
      for (const auto& parameter : provider->parameters) {
        if (seen.count(parameter.id) != 0) continue;
        parameterArray.addArrayElement(choc::value::createObject(
            {}, "name", parameter.id, "label", parameter.label, "value",
            parameter.defaultValue, "default", parameter.defaultValue, "min",
            0.0, "max", 1.0));
      }
    }

    fxArray.addArrayElement(choc::value::createObject(
        {}, "id", processor.id, "vendor", processor.vendor, "provider",
        processor.provider, "bypass", processor.bypass, "missing", missing,
        "unavailable", unavailable, "supported", supported, "groupId",
        ownerGroupId, "params", std::move(parameterArray)));
  }

  return choc::value::createObject(
      {}, "ok", true, "context", contextLabel(context), "profile",
      profileLabel(profile), "groupId", ownerGroupId, "providers",
      std::move(providerArray), "fx", std::move(fxArray));
}

choc::value::Value addProviderFx(MediaTrack* track,
                                 const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.event == nullptr) {
    return errorState("Select an event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid provider FX payload.");
  const std::string providerId =
      payload["provider"].getWithDefault<std::string>("");
  if (providerId.empty()) return errorState("Choose an effect provider.");

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const providers::Provider* provider = catalog.find(providerId);
  if (provider == nullptr) {
    return errorState("Provider \"" + providerId +
                      "\" is not installed. Install the package first.");
  }
  if (provider->kind != "effect") {
    return errorState("Provider \"" + providerId + "\" is not an effect.");
  }
  if (!provider->platformBinary) {
    return errorState("Provider \"" + providerId +
                      "\" has no binary for this platform.");
  }
  const exporter::ValidationTarget profile =
      exporter::currentValidationTarget();
  if (!exporter::providerSupported(profile, *provider)) {
    return errorState("Provider \"" + providerId +
                      "\" is not in the selected runtime profile.");
  }

  std::vector<metadata::ExtFxSpec> chain;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseExtFxChain(trackString(context.host, metadata::kExtFxKey),
                                 chain, issues)) {
    return errorState(issues.empty() ? "Existing provider FX chain is invalid."
                                     : issues.front().message);
  }

  metadata::ExtFxSpec processor;
  processor.id = layout::newUuidV7();
  processor.vendor = providerVendor(providerId);
  processor.provider = providerId;
  if (!metadata::isValidVendorSlug(processor.vendor)) {
    return errorState("Provider \"" + providerId +
                      "\" does not have a valid vendor prefix.");
  }
  for (const auto& parameter : provider->parameters) {
    processor.params[parameter.id] = parameter.defaultValue;
  }
  chain.push_back(std::move(processor));
  const std::string updated = metadata::serialiseExtFxChain(chain);
  setTrackString(context.host, metadata::kExtFxKey, updated);
  if (trackString(context.host, metadata::kExtFxKey) != updated) {
    return errorState("Could not save the provider FX on this track.");
  }
  return providerFxState(track);
}

choc::value::Value updateProviderFx(MediaTrack* track,
                                    const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.event == nullptr) {
    return errorState("Select an event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid provider FX payload.");
  const std::string id = payload["id"].getWithDefault<std::string>("");
  if (id.empty()) return errorState("Missing provider FX id.");

  std::vector<metadata::ExtFxSpec> chain;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseExtFxChain(trackString(context.host, metadata::kExtFxKey),
                                 chain, issues)) {
    return errorState(issues.empty() ? "Existing provider FX chain is invalid."
                                     : issues.front().message);
  }
  auto found = std::find_if(chain.begin(), chain.end(),
                            [&id](const metadata::ExtFxSpec& processor) {
                              return processor.id == id;
                            });
  if (found == chain.end()) return errorState("Provider FX not found.");

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const providers::Provider* provider = catalog.find(found->provider);
  found->params.clear();
  if (payload["params"].isArray()) {
    const int count = static_cast<int>(payload["params"].size());
    for (int index = 0; index < count; index += 1) {
      const auto entry = payload["params"][index];
      const std::string name = entry["name"].getWithDefault<std::string>("");
      const double value = entry["value"].getWithDefault<double>(0);
      if (name.empty() || !std::isfinite(value) || value < 0 || value > 1) {
        return errorState("Provider FX parameter \"" + name +
                          "\" must be normalized 0..1.");
      }
      if (provider != nullptr) {
        const auto declared = std::find_if(
            provider->parameters.begin(), provider->parameters.end(),
            [&name](const providers::Parameter& parameter) {
              return parameter.id == name;
            });
        if (declared == provider->parameters.end()) {
          return errorState("Provider \"" + provider->id +
                            "\" does not declare parameter \"" + name + "\".");
        }
      }
      found->params[name] = value;
    }
  }
  found->bypass = payload["bypass"].getWithDefault<bool>(false);

  const std::string updated = metadata::serialiseExtFxChain(chain);
  setTrackString(context.host, metadata::kExtFxKey, updated);
  if (trackString(context.host, metadata::kExtFxKey) != updated) {
    return errorState("Could not save the provider FX on this track.");
  }
  return providerFxState(track);
}

choc::value::Value removeProviderFx(MediaTrack* track,
                                    const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.event == nullptr) {
    return errorState("Select an event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid provider FX payload.");
  const std::string id = payload["id"].getWithDefault<std::string>("");
  if (id.empty()) return errorState("Missing provider FX id.");

  std::vector<metadata::ExtFxSpec> chain;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseExtFxChain(trackString(context.host, metadata::kExtFxKey),
                                 chain, issues)) {
    return errorState(issues.empty() ? "Existing provider FX chain is invalid."
                                     : issues.front().message);
  }
  const auto found =
      std::remove_if(chain.begin(), chain.end(),
                     [&id](const metadata::ExtFxSpec& processor) {
                       return processor.id == id;
                     });
  if (found == chain.end()) return errorState("Provider FX not found.");
  chain.erase(found, chain.end());
  const std::string updated = metadata::serialiseExtFxChain(chain);
  setTrackString(context.host, metadata::kExtFxKey, updated);
  if (trackString(context.host, metadata::kExtFxKey) != updated) {
    return errorState("Could not save the provider FX on this track.");
  }
  return providerFxState(track);
}

choc::value::Value bankState(MediaTrack* track) {
  HostContext context;
  if (!findContext(track, context) || context.bank == nullptr) {
    return errorState("Select a bank or a track inside a bank.");
  }
  if (GetTrack == nullptr || context.bank->trackIndex < 0) {
    return errorState("The bank folder no longer exists.");
  }
  MediaTrack* bankTrack = GetTrack(nullptr, context.bank->trackIndex);
  if (bankTrack == nullptr) {
    return errorState("The bank folder no longer exists.");
  }

  std::string name = trackString(bankTrack, metadata::kBankNameKey);
  if (name.empty()) name = trackDisplayName(bankTrack);

  const std::string reverbKey =
      std::string(metadata::kBankParameterPrefix) + "reverbSend";
  const std::string reverbText = trackString(bankTrack, reverbKey.c_str());
  double reverbSend = 0;
  if (!reverbText.empty()) {
    char* end = nullptr;
    const double parsed = std::strtod(reverbText.c_str(), &end);
    if (end != reverbText.c_str() && *end == '\0' && std::isfinite(parsed) &&
        parsed >= 0 && parsed <= 1) {
      reverbSend = parsed;
    }
  }

  return choc::value::createObject(
      {}, "ok", true, "context",
      "Bank \"" +
          (context.bank->name.empty() ? name : context.bank->name) + "\"",
      "bankId", context.bank->id, "name", name, "reverbSend", reverbSend);
}

choc::value::Value updateBank(MediaTrack* track,
                              const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.bank == nullptr) {
    return errorState("Select a bank or a track inside a bank.");
  }
  if (!payload.isObject()) return errorState("Invalid bank payload.");
  if (GetTrack == nullptr || context.bank->trackIndex < 0) {
    return errorState("The bank folder no longer exists.");
  }
  MediaTrack* bankTrack = GetTrack(nullptr, context.bank->trackIndex);
  if (bankTrack == nullptr) {
    return errorState("The bank folder no longer exists.");
  }

  const std::string name = trimmed(
      payload["name"].getWithDefault<std::string>(""));
  const double reverbSend = payload["reverbSend"].getWithDefault<double>(0);
  if (name.empty()) return errorState("The bank name must not be empty.");
  if (!std::isfinite(reverbSend) || reverbSend < 0 || reverbSend > 1) {
    return errorState("Reverb send must be between 0 and 1.");
  }

  const std::string reverbKey =
      std::string(metadata::kBankParameterPrefix) + "reverbSend";
  const std::string reverbText = std::to_string(reverbSend);
  setTrackString(bankTrack, metadata::kBankNameKey, name);
  setTrackString(bankTrack, reverbKey.c_str(), reverbText);
  if (GetSetMediaTrackInfo_String != nullptr) {
    GetSetMediaTrackInfo_String(bankTrack, "P_NAME",
                               const_cast<char*>(name.c_str()), true);
  }

  if (trackString(bankTrack, metadata::kBankNameKey) != name ||
      trackString(bankTrack, reverbKey.c_str()) != reverbText) {
    return errorState("Could not save the bank properties.");
  }
  return bankState(track);
}

choc::value::Value runtimeProfileState() {
  const exporter::ValidationTarget current =
      exporter::currentValidationTarget();
  const std::vector<exporter::RuntimeProfileEntry> entries =
      exporter::discoverRuntimeProfiles();

  auto profiles = choc::value::createEmptyArray();
  for (const auto& entry : entries) {
    providers::Capabilities capabilities;
    std::string error;
    const bool loaded =
        entry.valid &&
        providers::loadCapabilitiesFile(entry.path, capabilities, error);
    profiles.addArrayElement(choc::value::createObject(
        {}, "path", entry.path, "name", entry.name, "kind", entry.kind,
        "valid", entry.valid, "error", entry.error, "loaded", loaded, "codecs",
        stringArray(capabilities.codecs), "standardFx",
        stringArray(capabilities.standardFx), "providers",
        capabilityProviders(capabilities.providers)));
  }

  const bool fromEnvironment = exporter::runtimeProfileFromEnvironment();
  const std::string source =
      fromEnvironment ? "environment"
                      : (current.configured ? "file" : "none");
  const std::string currentName =
      current.loaded && !current.capabilities.name.empty()
          ? current.capabilities.name
          : current.path;

  return choc::value::createObject(
      {}, "ok", true, "directory", exporter::runtimeProfilesDirectory(),
      "currentPath", current.path, "currentName", currentName, "source",
      source, "loaded", current.loaded, "error", current.error, "codecs",
      stringArray(current.capabilities.codecs), "standardFx",
      stringArray(current.capabilities.standardFx), "providers",
      capabilityProviders(current.capabilities.providers), "profiles",
      std::move(profiles));
}

choc::value::Value selectRuntimeProfile(
    const choc::value::ValueView& payload) {
  if (!payload.isObject()) return errorState("Invalid profile payload.");
  const bool none = payload["none"].getWithDefault<bool>(false);
  const std::string path = payload["path"].getWithDefault<std::string>("");
  if (!none && path.empty()) return errorState("Choose a runtime profile.");

  std::string error;
  if (!exporter::setRuntimeProfilePath(none ? "" : path, error)) {
    return errorState(error);
  }
  return runtimeProfileState();
}

choc::value::Value chooseRuntimeProfileFile() {
  const exporter::ValidationTarget current =
      exporter::currentValidationTarget();
  std::string chosen;
  if (SproutGetUserFileName != nullptr) {
    char buffer[4096] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", current.path.c_str());
    if (!SproutGetUserFileName(1, "Sprout: Runtime profile",
                               current.path.c_str(),
                               "JSON files|*.json|All files|*.*", buffer,
                               static_cast<int>(sizeof(buffer)))) {
      return runtimeProfileState();
    }
    chosen = buffer;
  } else {
    if (GetUserInputs == nullptr) {
      return errorState("This REAPER build has no file picker.");
    }
    char buffer[2048] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", current.path.c_str());
    if (!GetUserInputs("Sprout: Runtime profile", 1,
                       "Capabilities JSON path (empty clears)", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return runtimeProfileState();
    }
    chosen = buffer;
  }

  std::string error;
  if (!exporter::setRuntimeProfilePath(chosen, error)) {
    return errorState(error);
  }
  return runtimeProfileState();
}

choc::value::Value exportBanksState() {
  const authoring::CreationResult prepared = authoring::prepareStableIds();
  if (!prepared.ok) return errorState("Sprout: " + prepared.message);

  const layout::ProjectLayout project = detectReaperLayout();
  auto bankArray = choc::value::createEmptyArray();
  for (const auto& bank : project.banks) {
    bankArray.addArrayElement(
        choc::value::createObject({}, "slug", bank.slug, "name", bank.name));
  }

  return choc::value::createObject(
      {}, "ok", true, "destination", exporter::defaultExportDestination(),
      "banks", std::move(bankArray), "warnings", stringArray(project.warnings),
      "errors", stringArray(project.errors));
}

choc::value::Value chooseExportDestination() {
  std::string destination;
  if (!exporter::chooseExportDestinationPath(destination)) {
    return choc::value::createObject({}, "ok", false, "cancelled", true);
  }
  return choc::value::createObject({}, "ok", true, "destination", destination);
}

choc::value::Value runExportBanks(const choc::value::ValueView& payload) {
  if (!payload.isObject()) return errorState("Invalid export payload.");
  exporter::ExportRequest request;
  request.destination =
      payload["destination"].getWithDefault<std::string>("");
  request.overwrite = payload["overwrite"].getWithDefault<bool>(false);
  if (payload["banks"].isArray()) {
    const int count = static_cast<int>(payload["banks"].size());
    for (int index = 0; index < count; index += 1) {
      const std::string slug =
          payload["banks"][index].getWithDefault<std::string>("");
      if (!slug.empty()) request.banks.push_back(slug);
    }
  }

  const exporter::ExportResult result = exporter::exportBanks(request);
  if (!result.ok) return errorState(result.message);
  return choc::value::createObject({}, "ok", true, "message", result.message);
}

choc::value::Value eventState(MediaTrack* track) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select a track inside a Sprout event.");
  }
  if (context.event == nullptr) {
    return errorState("Select an action or timeline event folder.");
  }
  return choc::value::createObject(
      {}, "ok", true, "context", contextLabel(context), "name",
      context.event->name, "type", context.event->type, "cooldown",
      context.event->cooldownSec);
}

choc::value::Value updateEvent(MediaTrack* track,
                               const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.event == nullptr) {
    return errorState("Select an action or timeline event folder.");
  }
  if (!payload.isObject()) return errorState("Invalid event payload.");

  const double cooldown = payload["cooldown"].getWithDefault<double>(0);
  if (!std::isfinite(cooldown) || cooldown < 0) {
    return errorState("Event cooldown must be zero or positive.");
  }

  MediaTrack* host =
      context.event->trackIndex >= 0
          ? GetTrack(nullptr, context.event->trackIndex)
          : nullptr;
  if (host == nullptr) return errorState("The event folder no longer exists.");
  setTrackString(host, metadata::kEventCooldownKey, formatNumber(cooldown));
  return eventState(track);
}

choc::value::Value playlistState(MediaTrack* track) {
  const layout::ProjectLayout project = detectReaperLayout();
  LayerRef ref;
  if (!findLayer(project, track, ref)) {
    return errorState("Select a variation pool layer track.");
  }
  if (ref.layer->mode != "playlist") {
    return errorState(
        "The selected track is not a fixed-lane variation pool. Enable fixed lanes "
        "and give the layer at least two lanes.");
  }

  std::vector<std::string> groups;
  std::vector<metadata::Issue> groupIssues;
  metadata::parseVariationGroupNames(
      trackString(track, metadata::kPlaylistGroupNamesKey), groups, groupIssues);
  const auto addGroup = [&groups](const std::string& group) {
    if (group.empty()) return;
    if (std::find(groups.begin(), groups.end(), group) == groups.end()) {
      groups.push_back(group);
    }
  };
  for (const auto& variation : ref.layer->variations) {
    addGroup(variation.group);
  }
  addGroup(ref.layer->playlistDefaultGroup);

  auto groupArray = choc::value::createEmptyArray();
  for (const std::string& group : groups) groupArray.addArrayElement(group);

  auto variationArray = choc::value::createEmptyArray();
  for (const auto& variation : ref.layer->variations) {
    const std::string name = variation.name.empty()
                                 ? "Lane " + std::to_string(variation.lane + 1)
                                 : variation.name;
    variationArray.addArrayElement(choc::value::createObject(
        {}, "lane", variation.lane, "name", name, "weight", variation.weight,
        "gainDb", variation.gainDb, "group", variation.group));
  }

  const std::string context =
      ref.eventName.empty()
          ? "Layer \"" + ref.layer->name + "\""
          : "Event \"" + ref.eventName + "\" / Layer \"" + ref.layer->name + "\"";

  return choc::value::createObject(
      {}, "ok", true, "context", context, "mode", ref.layer->playlistMode,
      "avoidRepeat", ref.layer->avoidImmediateRepeat, "selector",
      ref.layer->playlistSelector, "defaultGroup",
      ref.layer->playlistDefaultGroup, "groups", std::move(groupArray),
      "variations", std::move(variationArray));
}

choc::value::Value updatePlaylist(MediaTrack* track,
                                  const choc::value::ValueView& payload) {
  const layout::ProjectLayout project = detectReaperLayout();
  LayerRef ref;
  if (!findLayer(project, track, ref) || ref.layer->mode != "playlist") {
    return errorState("Select a fixed-lane variation pool layer track.");
  }
  if (!payload.isObject()) return errorState("Invalid variation pool payload.");

  const std::string mode = payload["mode"].getWithDefault<std::string>("");
  if (mode != "random" && mode != "shuffle" && mode != "round_robin" &&
      mode != "concurrent") {
    return errorState(
        "Variation pool mode must be random, shuffle, round_robin or concurrent.");
  }
  const bool avoidRepeat = payload["avoidRepeat"].getWithDefault<bool>(true);
  const std::string selector =
      payload["selector"].getWithDefault<std::string>("");
  const std::string defaultGroup =
      payload["defaultGroup"].getWithDefault<std::string>("");
  if (!selector.empty() && !metadata::isValidParameterName(selector)) {
    return errorState(
        "Playlist selector must match [A-Za-z_][A-Za-z0-9_]{0,63}.");
  }
  if (!defaultGroup.empty() && !validGroupName(defaultGroup)) {
    return errorState(
        "Default group must start with a letter or digit and use letters, digits, '.', '_' or '-'.");
  }

  std::map<int, VariationEdit> edits;
  if (payload["variations"].isArray()) {
    const auto variations = payload["variations"];
    for (uint32_t index = 0; index < variations.size(); index += 1) {
      const auto variation = variations[index];
      if (!variation.isObject()) continue;
      const int lane = variation["lane"].getWithDefault<int>(-1);
      if (lane < 0) continue;

      VariationEdit edit;
      edit.weight = variation["weight"].getWithDefault<double>(1);
      edit.gainDb = variation["gainDb"].getWithDefault<double>(0);
      edit.group = variation["group"].getWithDefault<std::string>("");
      if (!std::isfinite(edit.weight) || edit.weight <= 0) {
        return errorState("Variation weights must be greater than zero.");
      }
      if (!std::isfinite(edit.gainDb) || edit.gainDb < -96 ||
          edit.gainDb > 24) {
        return errorState("Variation gain must be between -96 and 24 dB.");
      }
      if (!edit.group.empty() && !validGroupName(edit.group)) {
        return errorState(
            "Variation group must start with a letter or digit and use letters, digits, '.', '_' or '-'.");
      }
      edits[lane] = edit;
    }
  }

  std::vector<std::string> declaredGroups;
  if (payload["groups"].isArray()) {
    const auto inputGroups = payload["groups"];
    for (uint32_t index = 0; index < inputGroups.size(); index += 1) {
      const std::string group =
          inputGroups[index].getWithDefault<std::string>("");
      if (group.empty()) continue;
      if (!validGroupName(group)) {
        return errorState(
            "Variation group names must start with a letter or digit and use letters, digits, '.', '_' or '-'.");
      }
      if (std::find(declaredGroups.begin(), declaredGroups.end(), group) ==
          declaredGroups.end()) {
        declaredGroups.push_back(group);
      }
    }
  } else {
    std::vector<metadata::Issue> groupIssues;
    metadata::parseVariationGroupNames(
        trackString(track, metadata::kPlaylistGroupNamesKey), declaredGroups,
        groupIssues);
  }

  std::set<std::string> assignedGroups;
  for (const auto& variation : ref.layer->variations) {
    const auto edit = edits.find(variation.lane);
    const std::string group = edit == edits.end() ? variation.group
                                                  : edit->second.group;
    if (group.empty()) continue;
    assignedGroups.insert(group);
    if (std::find(declaredGroups.begin(), declaredGroups.end(), group) ==
        declaredGroups.end()) {
      declaredGroups.push_back(group);
    }
  }
  if ((!declaredGroups.empty() || !assignedGroups.empty()) &&
      selector.empty()) {
    return errorState(
        "Variation groups need a selector name (for example surface).");
  }
  if (!defaultGroup.empty() &&
      assignedGroups.find(defaultGroup) == assignedGroups.end()) {
    return errorState(
        "Default group must match a variation group assigned to an item.");
  }
  if (!defaultGroup.empty() &&
      std::find(declaredGroups.begin(), declaredGroups.end(), defaultGroup) ==
          declaredGroups.end()) {
    declaredGroups.push_back(defaultGroup);
  }

  setTrackString(track, metadata::kPlaylistModeKey, mode);
  setTrackString(track, metadata::kPlaylistAvoidRepeatKey,
                 avoidRepeat ? "1" : "0");
  setTrackString(track, metadata::kPlaylistSelectorKey, selector);
  setTrackString(track, metadata::kPlaylistDefaultGroupKey, defaultGroup);
  setTrackString(track, metadata::kPlaylistGroupNamesKey,
                 metadata::serialiseVariationGroupNames(declaredGroups));

  std::map<int, std::string> laneGroups;
  for (const auto& variation : ref.layer->variations) {
    const auto edit = edits.find(variation.lane);
    if (edit == edits.end()) continue;
    if (!edit->second.group.empty()) {
      laneGroups[variation.lane] = edit->second.group;
    }
    auto* item = static_cast<MediaItem*>(variation.item);
    if (item == nullptr) continue;
    setItemString(item, metadata::kVariationWeightKey,
                  formatNumber(edit->second.weight));
    setItemGainDb(item, edit->second.gainDb);
    setItemString(item, metadata::kVariationGroupKey, edit->second.group);
  }
  setTrackString(track, metadata::kPlaylistGroupsKey,
                 metadata::serialisePlaylistGroups(laneGroups));

  return playlistState(track);
}

choc::value::Value scatterState(MediaTrack* track) {
  const layout::ProjectLayout project = detectReaperLayout();
  LayerRef ref;
  if (!findLayer(project, track, ref)) {
    return errorState("Select a scatter layer track.");
  }
  if (ref.layer->mode != "scatter") {
    return errorState("The selected layer is not a scatter layer.");
  }

  auto itemArray = choc::value::createEmptyArray();
  for (const auto& variation : ref.layer->variations) {
    const std::string name = variation.name.empty()
                                 ? "Lane " + std::to_string(variation.lane + 1)
                                 : variation.name;
    itemArray.addArrayElement(choc::value::createObject(
        {}, "lane", variation.lane, "name", name, "weight", variation.weight,
        "gainDb", variation.gainDb));
  }

  const std::string context =
      ref.eventName.empty()
          ? "Layer \"" + ref.layer->name + "\""
          : "Event \"" + ref.eventName + "\" / Layer \"" + ref.layer->name + "\"";

  return choc::value::createObject(
      {}, "ok", true, "context", context, "name", ref.layer->name, "spawnRate",
      ref.layer->scatterRate, "rateRandom", ref.layer->scatterRateRandom,
      "maxCount", ref.layer->scatterMaxCount, "maxConcurrent",
      ref.layer->scatterMaxConcurrent, "panSpread", ref.layer->scatterPanSpread,
      "gainRandomDb", ref.layer->scatterGainRandomDb, "pitchRandom",
      ref.layer->scatterPitchRandomSemitones, "cooldown",
      ref.layer->scatterCooldownSec, "avoidRepeat",
      ref.layer->scatterAvoidRepeat, "items", std::move(itemArray));
}

choc::value::Value updateScatter(MediaTrack* track,
                                 const choc::value::ValueView& payload) {
  const layout::ProjectLayout project = detectReaperLayout();
  LayerRef ref;
  if (!findLayer(project, track, ref) || ref.layer->mode != "scatter") {
    return errorState("Select a scatter layer track.");
  }
  if (!payload.isObject()) return errorState("Invalid scatter payload.");

  const double spawnRate = payload["spawnRate"].getWithDefault<double>(4);
  const double rateRandom = payload["rateRandom"].getWithDefault<double>(0.25);
  const int maxCount = payload["maxCount"].getWithDefault<int>(0);
  const int maxConcurrent = payload["maxConcurrent"].getWithDefault<int>(8);
  const double panSpread = payload["panSpread"].getWithDefault<double>(0.5);
  const double gainRandomDb =
      payload["gainRandomDb"].getWithDefault<double>(0);
  const double pitchRandom = payload["pitchRandom"].getWithDefault<double>(0);
  const double cooldown = payload["cooldown"].getWithDefault<double>(0);
  const bool avoidRepeat = payload["avoidRepeat"].getWithDefault<bool>(true);

  if (!std::isfinite(spawnRate) || spawnRate < 0 || spawnRate > 100) {
    return errorState("Spawn rate must be between 0 and 100 per second.");
  }
  if (!std::isfinite(rateRandom) || rateRandom < 0 || rateRandom > 1) {
    return errorState("Rate random must be between 0 and 1.");
  }
  if (maxCount < 0 || maxCount > 1000) {
    return errorState("Max count must be between 0 and 1000.");
  }
  if (maxConcurrent < 1 || maxConcurrent > 256) {
    return errorState("Max concurrent must be between 1 and 256.");
  }
  if (!std::isfinite(panSpread) || panSpread < 0 || panSpread > 1) {
    return errorState("Pan spread must be between 0 and 1.");
  }
  if (!std::isfinite(gainRandomDb) || gainRandomDb < 0 ||
      gainRandomDb > 60) {
    return errorState("Gain random must be between 0 and 60 dB.");
  }
  if (!std::isfinite(pitchRandom) || pitchRandom < 0 || pitchRandom > 48) {
    return errorState("Pitch random must be between 0 and 48 semitones.");
  }
  if (!std::isfinite(cooldown) || cooldown < 0 || cooldown > 60) {
    return errorState("Scatter cooldown must be between 0 and 60 seconds.");
  }

  setTrackString(track, metadata::kScatterRateKey, formatNumber(spawnRate));
  setTrackString(track, metadata::kScatterRateRandomKey,
                 formatNumber(rateRandom));
  setTrackString(track, metadata::kScatterMaxCountKey,
                 std::to_string(maxCount));
  setTrackString(track, metadata::kScatterMaxConcurrentKey,
                 std::to_string(maxConcurrent));
  setTrackString(track, metadata::kScatterPanSpreadKey,
                 formatNumber(panSpread));
  setTrackString(track, metadata::kScatterGainRandomKey,
                 formatNumber(gainRandomDb));
  setTrackString(track, metadata::kScatterPitchRandomKey,
                 formatNumber(pitchRandom));
  setTrackString(track, metadata::kScatterCooldownKey, formatNumber(cooldown));
  setTrackString(track, metadata::kScatterAvoidRepeatKey,
                 avoidRepeat ? "1" : "0");

  std::map<int, VariationEdit> edits;
  if (payload["items"].isArray()) {
    const auto items = payload["items"];
    for (uint32_t index = 0; index < items.size(); index += 1) {
      const auto item = items[index];
      if (!item.isObject()) continue;
      const int lane = item["lane"].getWithDefault<int>(-1);
      if (lane < 0) continue;

      VariationEdit edit;
      edit.weight = item["weight"].getWithDefault<double>(1);
      edit.gainDb = item["gainDb"].getWithDefault<double>(0);
      if (!std::isfinite(edit.weight) || edit.weight <= 0) {
        return errorState("Pool item weights must be greater than zero.");
      }
      if (!std::isfinite(edit.gainDb) || edit.gainDb < -96 ||
          edit.gainDb > 24) {
        return errorState("Pool item gain must be between -96 and 24 dB.");
      }
      edits[lane] = edit;
    }
  }

  for (const auto& variation : ref.layer->variations) {
    const auto edit = edits.find(variation.lane);
    if (edit == edits.end()) continue;
    auto* item = static_cast<MediaItem*>(variation.item);
    if (item == nullptr) continue;
    setItemString(item, metadata::kVariationWeightKey,
                  formatNumber(edit->second.weight));
    setItemGainDb(item, edit->second.gainDb);
  }

  return scatterState(track);
}

choc::value::Value addParameter(MediaTrack* track,
                                const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select a bank, event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid parameter payload.");

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const auto targets = buildTargets(context, catalog);
  const int targetIndex = payload["target"].getWithDefault<int>(-1);
  const int bindingIndex = payload["binding"].getWithDefault<int>(-1);
  if (targetIndex < 0 || targetIndex >= static_cast<int>(targets.size())) {
    return errorState("Unknown target.");
  }
  const auto& target = targets[static_cast<std::size_t>(targetIndex)];
  if (!target.supported) {
    return errorState("That target is not in the selected runtime profile.");
  }

  std::string name = payload["name"].getWithDefault<std::string>("");
  const double min = payload["min"].getWithDefault<double>(0);
  const double max = payload["max"].getWithDefault<double>(1);
  const double defaultValue = payload["default"].getWithDefault<double>(0);
  if (!metadata::isValidParameterName(name)) {
    return errorState(
        "Name must start with a letter or underscore and use only letters, "
        "digits and underscores.");
  }
  if (!std::isfinite(min) || !std::isfinite(max) || !std::isfinite(defaultValue) ||
      min >= max || defaultValue < min || defaultValue > max) {
    return errorState("Range and default are invalid.");
  }

  metadata::ParameterSpec parameter;
  parameter.id = layout::newUuidV7();
  parameter.name = name;
  parameter.label = name;
  parameter.min = min;
  parameter.max = max;
  parameter.defaultValue = defaultValue;
  parameter.hasTarget = true;
  parameter.target.scope = target.scope;
  parameter.target.groupId = target.groupId;
  parameter.target.layerId = target.layerId;
  parameter.target.fxId = target.fxId;

  if (target.kind == parameters::InstanceKind::ProviderFx) {
    const providers::Provider* provider = catalog.find(target.providerId);
    if (provider == nullptr ||
        bindingIndex < 0 ||
        bindingIndex >= static_cast<int>(provider->parameters.size())) {
      return errorState("Unknown provider parameter.");
    }
    if (min < 0 || max > 1 || defaultValue < 0 || defaultValue > 1) {
      return errorState("Provider parameters must stay inside 0..1.");
    }
    const auto& binding = provider->parameters[static_cast<std::size_t>(bindingIndex)];
    parameter.target.providerParam = binding.id;
    parameter.label = binding.label;
  } else {
    const auto properties = parameters::propertiesFor(target);
    if (bindingIndex < 0 || bindingIndex >= static_cast<int>(properties.size())) {
      return errorState("Unknown property.");
    }
    const auto& property =
        properties[static_cast<std::size_t>(bindingIndex)];
    if (min < property.min || max > property.max || defaultValue < property.min ||
        defaultValue > property.max) {
      return errorState("Range is outside the property's legal range.");
    }
    parameter.target.property = property.name;
  }

  std::vector<metadata::ParameterSpec> parameters;
  std::vector<metadata::Issue> issues;
  metadata::parseParameters(trackString(context.host, metadata::kParamsKey),
                            parameters, issues);
  if (!issues.empty()) return errorState(issues.front().message);

  const std::string key = metadata::parameterTargetKey(parameter);
  for (const auto& existing : parameters) {
    if (existing.name == parameter.name) {
      return errorState("That public name is already in use.");
    }
    if (!key.empty() && metadata::parameterTargetKey(existing) == key) {
      return errorState("Another parameter already drives that target.");
    }
  }
  parameters.push_back(std::move(parameter));
  setTrackString(context.host, metadata::kParamsKey,
                 metadata::serialiseParameters(parameters));
  return parametersState(track);
}

choc::value::Value updateParameter(MediaTrack* track,
                                   const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select a bank, event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid parameter payload.");
  const std::string id = payload["id"].getWithDefault<std::string>("");
  if (id.empty()) return errorState("Missing parameter id.");

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const auto targets = buildTargets(context, catalog);
  const int targetIndex = payload["target"].getWithDefault<int>(-1);
  const int bindingIndex = payload["binding"].getWithDefault<int>(-1);
  if (targetIndex < 0 || targetIndex >= static_cast<int>(targets.size())) {
    return errorState("Unknown target.");
  }
  const auto& target = targets[static_cast<std::size_t>(targetIndex)];
  if (!target.supported) {
    return errorState("That target is not in the selected runtime profile.");
  }

  const std::string name = payload["name"].getWithDefault<std::string>("");
  const double min = payload["min"].getWithDefault<double>(0);
  const double max = payload["max"].getWithDefault<double>(1);
  const double defaultValue = payload["default"].getWithDefault<double>(0);
  if (!metadata::isValidParameterName(name)) {
    return errorState(
        "Name must start with a letter or underscore and use only letters, "
        "digits and underscores.");
  }
  if (!std::isfinite(min) || !std::isfinite(max) || !std::isfinite(defaultValue) ||
      min >= max || defaultValue < min || defaultValue > max) {
    return errorState("Range and default are invalid.");
  }

  std::vector<metadata::ParameterSpec> parameters;
  std::vector<metadata::Issue> issues;
  metadata::parseParameters(trackString(context.host, metadata::kParamsKey),
                            parameters, issues);
  if (!issues.empty()) return errorState(issues.front().message);

  auto found = std::find_if(parameters.begin(), parameters.end(),
                            [&id](const metadata::ParameterSpec& parameter) {
                              return parameter.id == id;
                            });
  if (found == parameters.end()) return errorState("Parameter not found.");

  metadata::ParameterSpec updated = *found;
  updated.name = name;
  updated.label = name;
  updated.min = min;
  updated.max = max;
  updated.defaultValue = defaultValue;
  updated.hasTarget = true;
  updated.target = metadata::ParameterTarget{};
  updated.target.scope = target.scope;
  updated.target.groupId = target.groupId;
  updated.target.layerId = target.layerId;
  updated.target.fxId = target.fxId;

  if (target.kind == parameters::InstanceKind::ProviderFx) {
    const providers::Provider* provider = catalog.find(target.providerId);
    if (provider == nullptr ||
        bindingIndex < 0 ||
        bindingIndex >= static_cast<int>(provider->parameters.size())) {
      return errorState("Unknown provider parameter.");
    }
    if (min < 0 || max > 1 || defaultValue < 0 || defaultValue > 1) {
      return errorState("Provider parameters must stay inside 0..1.");
    }
    const auto& binding =
        provider->parameters[static_cast<std::size_t>(bindingIndex)];
    updated.target.providerParam = binding.id;
    updated.label = binding.label;
  } else {
    const auto properties = parameters::propertiesFor(target);
    if (bindingIndex < 0 || bindingIndex >= static_cast<int>(properties.size())) {
      return errorState("Unknown property.");
    }
    const auto& property =
        properties[static_cast<std::size_t>(bindingIndex)];
    if (min < property.min || max > property.max || defaultValue < property.min ||
        defaultValue > property.max) {
      return errorState("Range is outside the property's legal range.");
    }
    updated.target.property = property.name;
  }

  const std::string key = metadata::parameterTargetKey(updated);
  for (const auto& existing : parameters) {
    if (existing.id == id) continue;
    if (existing.name == updated.name) {
      return errorState("That public name is already in use.");
    }
    if (!key.empty() && metadata::parameterTargetKey(existing) == key) {
      return errorState("Another parameter already drives that target.");
    }
  }
  *found = std::move(updated);
  setTrackString(context.host, metadata::kParamsKey,
                 metadata::serialiseParameters(parameters));
  return parametersState(track);
}

choc::value::Value addStandardFx(MediaTrack* track,
                                 const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select an event or group folder track.");
  }
  if (context.event == nullptr) {
    return errorState("Runtime FX live on an event or group folder, not a bank.");
  }
  if (!payload.isObject()) return errorState("Invalid FX payload.");
  const std::string type = payload["type"].getWithDefault<std::string>("");
  if (!metadata::isKnownFxType(type)) {
    return errorState("Unknown standard FX type.");
  }
  const exporter::ValidationTarget profile =
      exporter::currentValidationTarget();
  if (!exporter::standardFxSupported(profile, type)) {
    return errorState("Standard FX \"" + type +
                      "\" is not in the selected runtime profile.");
  }

  std::vector<metadata::FxSpec> fx;
  std::vector<metadata::Issue> issues;
  const std::string original = trackString(context.host, metadata::kFxKey);
  if (!metadata::parseFxChain(original, fx, issues)) {
    return errorState(issues.empty() ? "Existing FX chain is invalid."
                                     : issues.front().message);
  }

  metadata::FxSpec processor;
  processor.id = layout::newUuidV7();
  processor.type = type;
  parameters::InstanceOption option;
  option.kind = parameters::InstanceKind::StandardFx;
  option.fxType = type;
  for (const auto& property : parameters::propertiesFor(option)) {
    processor.params[property.name] = property.defaultValue;
  }
  fx.push_back(std::move(processor));
  const std::string updated = metadata::serialiseFxChain(fx);
  setTrackString(context.host, metadata::kFxKey, updated);
  if (trackString(context.host, metadata::kFxKey) != updated) {
    return errorState("Could not save the standard FX on this track.");
  }
  return standardFxState(track);
}

choc::value::Value updateStandardFx(MediaTrack* track,
                                    const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.event == nullptr) {
    return errorState("Select an event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid FX payload.");
  const std::string id = payload["id"].getWithDefault<std::string>("");
  if (id.empty()) return errorState("Missing FX id.");

  std::vector<metadata::FxSpec> fx;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseFxChain(trackString(context.host, metadata::kFxKey), fx,
                              issues)) {
    return errorState(issues.empty() ? "Existing FX chain is invalid."
                                     : issues.front().message);
  }
  auto found = std::find_if(fx.begin(), fx.end(),
                            [&id](const metadata::FxSpec& processor) {
                              return processor.id == id;
                            });
  if (found == fx.end()) return errorState("FX processor not found.");

  parameters::InstanceOption option;
  option.kind = parameters::InstanceKind::StandardFx;
  option.fxType = found->type;
  const auto properties = parameters::propertiesFor(option);
  found->params.clear();
  if (payload["params"].isArray()) {
    const int count = static_cast<int>(payload["params"].size());
    for (int index = 0; index < count; index += 1) {
      const auto entry = payload["params"][index];
      const std::string name = entry["name"].getWithDefault<std::string>("");
      const double value = entry["value"].getWithDefault<double>(0);
      const auto property = std::find_if(
          properties.begin(), properties.end(),
          [&name](const parameters::PropertyOption& candidate) {
            return candidate.name == name;
          });
      if (property == properties.end() || !std::isfinite(value) ||
          value < property->min || value > property->max) {
        return errorState("Invalid FX parameter \"" + name + "\".");
      }
      found->params[name] = value;
    }
  }
  found->bypass = payload["bypass"].getWithDefault<bool>(false);

  setTrackString(context.host, metadata::kFxKey,
                 metadata::serialiseFxChain(fx));
  return standardFxState(track);
}

choc::value::Value removeStandardFx(MediaTrack* track,
                                    const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context) || context.event == nullptr) {
    return errorState("Select an event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid FX payload.");
  const std::string id = payload["id"].getWithDefault<std::string>("");
  if (id.empty()) return errorState("Missing FX id.");

  std::vector<metadata::FxSpec> fx;
  std::vector<metadata::Issue> issues;
  if (!metadata::parseFxChain(trackString(context.host, metadata::kFxKey), fx,
                              issues)) {
    return errorState(issues.empty() ? "Existing FX chain is invalid."
                                     : issues.front().message);
  }
  const auto found =
      std::remove_if(fx.begin(), fx.end(),
                     [&id](const metadata::FxSpec& processor) {
                       return processor.id == id;
                     });
  if (found == fx.end()) return errorState("FX processor not found.");
  fx.erase(found, fx.end());
  setTrackString(context.host, metadata::kFxKey,
                 metadata::serialiseFxChain(fx));
  return standardFxState(track);
}

choc::value::Value removeParameter(MediaTrack* track,
                                   const choc::value::ValueView& payload) {
  HostContext context;
  if (!findContext(track, context)) {
    return errorState("Select a bank, event or group folder track.");
  }
  if (!payload.isObject()) return errorState("Invalid parameter payload.");
  const std::string id = payload["id"].getWithDefault<std::string>("");
  if (id.empty()) return errorState("Missing parameter id.");

  std::vector<metadata::ParameterSpec> parameters;
  std::vector<metadata::Issue> issues;
  metadata::parseParameters(trackString(context.host, metadata::kParamsKey),
                            parameters, issues);
  if (!issues.empty()) return errorState(issues.front().message);

  const auto found =
      std::remove_if(parameters.begin(), parameters.end(),
                     [&id](const metadata::ParameterSpec& parameter) {
                       return parameter.id == id;
                     });
  if (found == parameters.end()) return errorState("Parameter not found.");
  parameters.erase(found, parameters.end());
  setTrackString(context.host, metadata::kParamsKey,
                 metadata::serialiseParameters(parameters));
  return parametersState(track);
}

}  // namespace sprout::web_actions

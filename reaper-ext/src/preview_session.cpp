#include "preview_session.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "preview_session_json.h"
#include "reaper_api.h"
#include "reaper_layout.h"

namespace sprout::preview_session {
namespace {

void trace(const std::string& text) {
  std::ofstream stream("/tmp/sprout-preview-handoff.log", std::ios::app);
  stream << text << '\n';
}

std::string trackName(MediaTrack* track) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[512] = {};
  if (!GetSetMediaTrackInfo_String(track, "P_NAME", buffer, false)) return {};
  return std::string(buffer);
}

std::string projectDirectory() {
  if (GetProjectPath == nullptr) return {};
  char buffer[4096] = {};
  GetProjectPath(buffer, static_cast<int>(sizeof(buffer)));
  return std::string(buffer);
}

std::string absoluteAudioPath(const std::string& path) {
  if (path.empty()) return path;
  std::filesystem::path media(path);
  if (media.is_relative()) {
    const std::string directory = projectDirectory();
    if (!directory.empty()) media = std::filesystem::path(directory) / media;
  }
  return media.lexically_normal().string();
}

std::vector<int> trackDepths(int count) {
  std::vector<int> depths(static_cast<std::size_t>(count), 0);
  int depth = 0;
  for (int index = 0; index < count; index += 1) {
    depths[static_cast<std::size_t>(index)] = depth;
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr) continue;
    depth += static_cast<int>(GetMediaTrackInfo_Value(track, "I_FOLDERDEPTH"));
    if (depth < 0) depth = 0;
  }
  return depths;
}

int subtreeEnd(const std::vector<int>& depths, int start) {
  if (start < 0 || start >= static_cast<int>(depths.size())) return start;
  int end = start;
  while (end + 1 < static_cast<int>(depths.size()) &&
         depths[static_cast<std::size_t>(end + 1)] > depths[start]) {
    end += 1;
  }
  return end;
}

struct Choice {
  const layout::LayoutBank* bank = nullptr;
  const layout::LayoutEvent* event = nullptr;
};

Choice chooseEvent(const layout::ProjectLayout& project, int selected) {
  const int count = CountTracks(nullptr);
  const std::vector<int> depths = trackDepths(count);

  for (const auto& bank : project.banks) {
    for (const auto& event : bank.events) {
      if (event.trackIndex < 0) continue;
      const int end = subtreeEnd(depths, event.trackIndex);
      if (selected >= event.trackIndex && selected <= end) {
        return {&bank, &event};
      }
    }
  }

  for (const auto& bank : project.banks) {
    if (!bank.events.empty()) return {&bank, &bank.events.front()};
  }
  return {};
}

std::filesystem::path sessionRoot() {
#if defined(_WIN32)
  const char* appData = std::getenv("APPDATA");
  if (appData == nullptr || appData[0] == '\0') return {};
  return std::filesystem::path(appData) / "Sprout";
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0') return {};
  return std::filesystem::path(home) / "Library" / "Application Support" /
         "Sprout";
#else
  const char* config = std::getenv("XDG_CONFIG_HOME");
  if (config != nullptr && config[0] != '\0') {
    return std::filesystem::path(config) / "sprout";
  }
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0') return {};
  return std::filesystem::path(home) / ".config" / "sprout";
#endif
}

bool writeAtomic(const std::filesystem::path& path, const std::string& text,
                 std::string& error) {
  const std::filesystem::path temporary = path.string() + ".tmp";
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    if (!stream) {
      error = "could not write " + temporary.string();
      return false;
    }
    stream << text;
    if (!stream) {
      error = "could not finish " + temporary.string();
      return false;
    }
  }

  // POSIX rename replaces atomically. Windows refuses to replace an existing
  // file, so fall back to remove-then-rename there.
  std::error_code code;
  std::filesystem::rename(temporary, path, code);
  if (code) {
    code.clear();
    std::filesystem::remove(path, code);
    code.clear();
    std::filesystem::rename(temporary, path, code);
  }
  if (code) {
    error = "could not replace " + path.string() + ": " + code.message();
    return false;
  }
  return true;
}

bool containsName(const std::string& name) {
  std::string lower = name;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return lower.find("sproutpreview") != std::string::npos;
}

bool findPlugin(MediaTrack*& track, int& fx) {
  if (CountTracks == nullptr || GetTrack == nullptr || TrackFX_GetCount == nullptr ||
      TrackFX_GetFXName == nullptr) {
    return false;
  }
  const int count = CountTracks(nullptr);
  for (int index = 0; index < count; index += 1) {
    MediaTrack* candidate = GetTrack(nullptr, index);
    if (candidate == nullptr) continue;
    const int fxCount = TrackFX_GetCount(candidate);
    for (int fxIndex = 0; fxIndex < fxCount; fxIndex += 1) {
      char name[512] = {};
      if (!TrackFX_GetFXName(candidate, fxIndex, name,
                             static_cast<int>(sizeof(name)))) {
        continue;
      }
      if (containsName(name)) {
        track = candidate;
        fx = fxIndex;
        return true;
      }
    }
  }
  return false;
}

bool ensurePlugin(std::string& error) {
  if (TrackFX_AddByName == nullptr || TrackFX_Show == nullptr) {
    error = "this REAPER build is missing the FX APIs";
    return false;
  }

  MediaTrack* track = nullptr;
  int fx = -1;
  if (findPlugin(track, fx)) {
    trace("ensurePlugin found \"" + trackName(track) + "\" fx=" +
          std::to_string(fx));
    // Event focus mutes non-event tracks, including the preview bus.
    SetMediaTrackInfo_Value(track, "B_MUTE", 0.0);
    TrackFX_Show(track, fx, 3);
    return true;
  }

  const int count = CountTracks(nullptr);
  for (int index = 0; index < count; index += 1) {
    MediaTrack* candidate = GetTrack(nullptr, index);
    if (candidate == nullptr) continue;
    const std::string name = trackName(candidate);
    // Reuse tracks created by older builds that still carry the old name.
    if (name == "Sprout Player" || name == "Sprout Preview") {
      track = candidate;
      break;
    }
  }
  if (track == nullptr) {
    trace("ensurePlugin creating Sprout Player track");
    InsertTrackAtIndex(count, true);
    track = GetTrack(nullptr, count);
    if (track == nullptr) {
      error = "could not create the Sprout Player track";
      trace("ensurePlugin failed: " + error);
      return false;
    }
    if (GetSetMediaTrackInfo_String != nullptr) {
      char name[] = "Sprout Player";
      GetSetMediaTrackInfo_String(track, "P_NAME", name, true);
    }
    SetMediaTrackInfo_Value(track, "B_MUTE", 0.0);
    SetMediaTrackInfo_Value(track, "D_VOL", 1.0);
  }
  if (track != nullptr) SetMediaTrackInfo_Value(track, "B_MUTE", 0.0);

  const char* candidates[] = {
      "VST3: Sprout Player (Sprout)",
      "CLAP: Sprout Player (Sprout)",
      "Sprout Player (Sprout)",
      "VST3: Sprout Player",
      "Sprout Player",
      // Older builds exposed the bundled binary name as the display name.
      "VST3: SproutPreview (Sprout)",
      "CLAP: SproutPreview (Sprout)",
      "SproutPreview (Sprout)",
      "VST3: SproutPreview",
      "SproutPreview",
  };
  for (const char* candidate : candidates) {
    const int added = TrackFX_AddByName(track, candidate, false, 1);
    if (added >= 0) {
      fx = added;
      trace(std::string("ensurePlugin added \"") + candidate +
            "\" fx=" + std::to_string(fx));
      break;
    }
  }
  if (fx < 0) {
    error =
        "could not add Sprout Player. Install the CLAP/VST3/AU plugin, then run "
        "Preview in Sprout Player again.";
    trace("ensurePlugin failed: " + error);
    return false;
  }

  TrackFX_Show(track, fx, 3);
  if (UpdateArrange != nullptr) UpdateArrange();
  return true;
}

}  // namespace

Result previewInPlugin() {
  trace("previewInPlugin start");
  if (CountTracks == nullptr || GetTrack == nullptr || GetSelectedTrack == nullptr ||
      GetSetMediaTrackInfo_String == nullptr || GetProjectPath == nullptr) {
    trace("previewInPlugin failed: missing preview APIs");
    return {false, "Sprout: this REAPER build is missing the preview APIs."};
  }

  const int count = CountTracks(nullptr);
  MediaTrack* selectedTrack = GetSelectedTrack(nullptr, 0);
  int selected = -1;
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == selectedTrack) {
      selected = index;
      break;
    }
  }
  trace("selected index=" + std::to_string(selected) + " track=\"" +
        trackName(selectedTrack) + "\"");

  const layout::ProjectLayout project = detectReaperLayout();
  trace("layout banks=" + std::to_string(project.banks.size()) +
        " errors=" + std::to_string(project.errors.size()));
  if (project.banks.empty()) {
    trace("previewInPlugin failed: no banks");
    return {false, "Sprout: no banks found. Create a bank first."};
  }
  if (!project.errors.empty()) {
    trace("previewInPlugin failed: " + project.errors.front());
    return {false, "Sprout: fix the layout before previewing: " +
                       project.errors.front()};
  }

  const Choice choice = chooseEvent(project, selected);
  if (choice.bank == nullptr || choice.event == nullptr) {
    trace("previewInPlugin failed: no event choice");
    return {false, "Sprout: could not find an event to preview."};
  }
  trace("choice bank=\"" + choice.bank->name + "\" event=\"" +
        choice.event->name + "\"");

  const std::filesystem::path root = sessionRoot();
  if (root.empty()) {
    return {false, "Sprout: could not resolve the preview session directory."};
  }

  const char* sessionOverride = std::getenv("SPROUT_PREVIEW_SESSION");
  const std::filesystem::path sessionFile =
      sessionOverride != nullptr && sessionOverride[0] != '\0'
          ? std::filesystem::path(sessionOverride)
          : root / "preview-session.json";
  const std::filesystem::path bankDirectory =
      sessionFile.parent_path() / "preview-bank";
  const std::filesystem::path bankFile = bankDirectory / "bank.json";

  std::error_code code;
  std::filesystem::create_directories(bankDirectory, code);
  if (code) {
    return {false, "Sprout: could not create " + bankDirectory.string() + ": " +
                       code.message()};
  }

  std::string error;
  const std::string bankJson =
      buildBankJson(*choice.bank, *choice.event, absoluteAudioPath);
  if (!writeAtomic(bankFile, bankJson, error)) {
    trace("previewInPlugin failed writing bank: " + error);
    return {false, "Sprout: " + error};
  }
  trace("wrote bank " + bankFile.string());

  std::string segmentId = choice.event->startSegmentId;
  if (segmentId.empty() && !choice.event->segments.empty()) {
    segmentId = choice.event->segments.front().id;
  }

  if (GetPlayState != nullptr && (GetPlayState() & 1) != 0 &&
      Main_OnCommand != nullptr) {
    Main_OnCommand(1016, 0);
  }

  if (!ensurePlugin(error)) {
    trace("previewInPlugin failed ensuring plugin: " + error);
    return {false, "Sprout: preview bank written to " + bankFile.string() +
                       ", but " + error};
  }
  trace("plugin ready");

  // Write the session last so an existing plugin instance notices the change
  // and plays. A plugin created while opening a project records the old mtime
  // and loads the bank without starting playback.
  const std::string sessionJson =
      buildSessionJson(bankFile.string(), choice.event->id, segmentId, true);
  if (!writeAtomic(sessionFile, sessionJson, error)) {
    trace("previewInPlugin failed writing session: " + error);
    return {false, "Sprout: the plugin is open, but " + error};
  }
  trace("wrote session " + sessionFile.string());

  if (UpdateArrange != nullptr) UpdateArrange();
  trace("previewInPlugin ok");
  return {true, "Sprout: previewing \"" + choice.event->name +
                    "\" in Sprout Player (" + choice.bank->name + ")."};
}

}  // namespace sprout::preview_session

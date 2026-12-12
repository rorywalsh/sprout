#include "export_reaper.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

#include "authoring.h"
#include "export/gate.h"
#include "export/manifest.h"
#include "export/plan.h"
#include "export/staging.h"
#include "export/wav.h"
#include "version.h"
#include "layout/layout.h"
#include "menu_picker.h"
#include "providers/provider_catalog.h"
#include "reaper_api.h"
#include "reaper_layout.h"

namespace sprout::exporter {
namespace {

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

int subtreeEndAtDepth(const std::vector<int>& depths, int start) {
  const int depth = depths[static_cast<std::size_t>(start)];
  int end = start;
  for (std::size_t index = static_cast<std::size_t>(start + 1); index < depths.size();
       index += 1) {
    if (depths[index] <= depth) break;
    end = static_cast<int>(index);
  }
  return end;
}

constexpr double kPi = 3.14159265358979323846;

double fadeShapeGain(double progress, int shape) {
  progress = std::clamp(progress, 0.0, 1.0);
  if (shape == 0) return progress;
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

std::string trackExtension(MediaTrack* track, const char* key) {
  char buffer[512] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

int selectedTrackIndex(int count) {
  if (GetSelectedTrack == nullptr) return -1;
  MediaTrack* selected = GetSelectedTrack(nullptr, 0);
  if (selected == nullptr) return -1;

  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == selected) return index;
  }
  return -1;
}

int selectedBankOrdinal(const layout::ProjectLayout& projectLayout) {
  const int count = CountTracks(nullptr);
  const std::vector<int> depths = trackDepths(count);
  const int selected = selectedTrackIndex(count);

  int ordinal = -1;
  int current = -1;

  for (int index = 0; index < count; index += 1) {
    if (depths[static_cast<std::size_t>(index)] != 0) continue;
    MediaTrack* track = GetTrack(nullptr, index);
    if (track == nullptr || trackExtension(track, "SPROUT_BANK_ID").empty()) continue;

    current += 1;
    const int end = subtreeEndAtDepth(depths, index);
    if (selected >= index && selected <= end) ordinal = current;
    index = end;
  }

  if (ordinal >= 0 && ordinal < static_cast<int>(projectLayout.banks.size())) {
    return ordinal;
  }
  return static_cast<int>(projectLayout.banks.size()) - 1;
}

std::filesystem::path stagingRoot() {
  if (const char* overridePath = std::getenv("SPROUT_STAGING_ROOT")) {
    if (overridePath[0] != '\0') return std::filesystem::path(overridePath);
  }

  std::filesystem::path start;
  if (EnumProjects != nullptr) {
    char projectFile[2048] = {};
    if (EnumProjects(-1, projectFile, static_cast<int>(sizeof(projectFile))) != nullptr) {
      start = std::filesystem::path(projectFile).parent_path();
    }
  }
  if (start.empty()) start = std::filesystem::current_path();

  for (auto directory = start; !directory.empty();) {
    std::error_code code;
    if (std::filesystem::exists(directory / ".git", code) ||
        std::filesystem::exists(directory / "pnpm-workspace.yaml", code)) {
      return directory / "build" / "export-staging";
    }
    const std::filesystem::path parent = directory.parent_path();
    if (parent == directory) break;
    directory = parent;
  }

  return std::filesystem::current_path() / "build" / "export-staging";
}

/** Default export destination: the open project's folder, otherwise the cwd. */
std::filesystem::path defaultExportRoot() {
  if (EnumProjects != nullptr) {
    char projectFile[2048] = {};
    if (EnumProjects(-1, projectFile, static_cast<int>(sizeof(projectFile))) != nullptr &&
        projectFile[0] != '\0') {
      return std::filesystem::path(projectFile).parent_path();
    }
  }
  return std::filesystem::current_path();
}

std::string trimText(const std::string& value) {
  const std::size_t first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const std::size_t last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::filesystem::path sproutUserDirectory() {
#if defined(_WIN32)
  const char* appData = std::getenv("APPDATA");
  if (appData != nullptr && appData[0] != '\0') {
    return std::filesystem::path(appData) / "Sprout";
  }
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  if (home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / "Library" / "Application Support" /
           "Sprout";
  }
#else
  const char* config = std::getenv("XDG_CONFIG_HOME");
  if (config != nullptr && config[0] != '\0') {
    return std::filesystem::path(config) / "sprout";
  }
  const char* home = std::getenv("HOME");
  if (home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".config" / "sprout";
  }
#endif
  return {};
}

std::filesystem::path runtimeProfileConfigPath() {
  const std::filesystem::path directory = sproutUserDirectory();
  return directory.empty() ? std::filesystem::path{}
                           : directory / "runtime-profile.txt";
}

std::filesystem::path legacyProfileConfigPath() {
  const std::filesystem::path directory = sproutUserDirectory();
  return directory.empty() ? std::filesystem::path{}
                           : directory / "validation-target.txt";
}

std::filesystem::path olderProfileConfigPath() {
  const std::filesystem::path directory = sproutUserDirectory();
  return directory.empty() ? std::filesystem::path{}
                           : directory / "target-capabilities.txt";
}

std::string stripQuotes(std::string value) {
  value = trimText(value);
  if (value.size() >= 2 &&
      ((value.front() == '"' && value.back() == '"') ||
       (value.front() == '\'' && value.back() == '\''))) {
    value = value.substr(1, value.size() - 2);
  }
  return trimText(value);
}

std::filesystem::path resolveUserPath(const std::string& text,
                                      std::vector<std::string>* tried = nullptr) {
  std::string expanded = text;
  if (!expanded.empty() && expanded.front() == '~') {
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] != '\0') {
      expanded = std::string(home) + expanded.substr(1);
    }
  }

  const std::filesystem::path input(expanded);
  if (input.is_absolute()) return input;

  std::vector<std::filesystem::path> candidates;
  candidates.push_back(std::filesystem::current_path() / input);
  candidates.push_back(defaultExportRoot() / input);
  const std::filesystem::path sproutDirectory =
      runtimeProfileConfigPath().parent_path();
  if (!sproutDirectory.empty()) candidates.push_back(sproutDirectory / input);

  for (const auto& candidate : candidates) {
    std::error_code code;
    if (std::filesystem::is_regular_file(candidate, code)) {
      return std::filesystem::absolute(candidate, code);
    }
    if (tried != nullptr) tried->push_back(candidate.string());
  }
  return sproutDirectory.empty() ? candidates.front()
                                 : sproutDirectory / input;
}

#ifdef _WIN32
/** Native Windows folder picker, used when REAPER has no GetUserFileName. */
std::string chooseFolderNative(const std::string& title) {
  const HRESULT initialised =
      CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  const bool shouldUninitialise = SUCCEEDED(initialised);

  const std::wstring wideTitle(title.begin(), title.end());
  wchar_t displayName[MAX_PATH] = {};
  BROWSEINFOW info{};
  info.hwndOwner = GetMainHwnd != nullptr ? GetMainHwnd() : nullptr;
  info.lpszTitle = wideTitle.c_str();
  info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
  info.pszDisplayName = displayName;

  std::string result;
  PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&info);
  if (pidl != nullptr) {
    wchar_t path[MAX_PATH] = {};
    if (SHGetPathFromIDListW(pidl, path)) {
      const int length =
          WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
      if (length > 0) {
        std::vector<char> buffer(static_cast<std::size_t>(length));
        WideCharToMultiByte(CP_UTF8, 0, path, -1, buffer.data(), length, nullptr,
                            nullptr);
        result = buffer.data();
      }
    }
    CoTaskMemFree(pidl);
  }

  if (shouldUninitialise) CoUninitialize();
  return result;
}
#endif

/** Choose a destination folder with the best picker this build supports. */
bool chooseExportDestination(const std::string& title, std::string& destination) {
  const std::filesystem::path initial = defaultExportRoot();

  if (SproutGetUserFileName != nullptr) {
    char buffer[4096] = {};
    if (!SproutGetUserFileName(3, title.c_str(), initial.string().c_str(), "", buffer,
                               static_cast<int>(sizeof(buffer)))) {
      return false;
    }
    destination = buffer;
    return !destination.empty();
  }

#ifdef _WIN32
  destination = chooseFolderNative(title);
  return !destination.empty();
#else
  if (GetUserInputs == nullptr) return false;
  char buffer[4096] = {};
  std::snprintf(buffer, sizeof(buffer), "%s", initial.string().c_str());
  if (!GetUserInputs(title.c_str(), 1, "Destination folder", buffer,
                     static_cast<int>(sizeof(buffer)))) {
    return false;
  }
  destination = buffer;
  return !destination.empty();
#endif
}

bool renderVariation(const layout::LayoutVariation& variation,
                     const std::filesystem::path& output, std::string& error,
                     std::string& warning) {
  if (variation.audio.empty()) {
    error = "variation \"" + variation.name + "\" has no audio source";
    return false;
  }
  if (PCM_Source_CreateFromFile == nullptr) {
    error = "this REAPER build cannot read media sources";
    return false;
  }

  PCM_source* source = PCM_Source_CreateFromFile(variation.audio.c_str());
  if (source == nullptr || !source->IsAvailable()) {
    if (source != nullptr) delete source;
    error = "could not read " + variation.audio;
    return false;
  }

  int channels = source->GetNumChannels();
  if (channels < 1) {
    delete source;
    error = "\"" + variation.name + "\" has no audio channels";
    return false;
  }
  if (channels > 2) channels = 2;

  const double sourceLength = source->GetLength();
  const double startOffset = std::max(0.0, variation.startOffset);
  if (sourceLength <= startOffset) {
    delete source;
    error = "\"" + variation.name + "\" starts beyond the end of its source";
    return false;
  }

  const std::int64_t totalFrames = static_cast<std::int64_t>(
      exporting::outputFrameCount(variation.length, sourceLength, startOffset,
                                  variation.loop, 48000));
  if (totalFrames <= 0) {
    delete source;
    error = "\"" + variation.name + "\" is shorter than one sample";
    return false;
  }

  exporting::WavWriter writer;
  if (!writer.open(output.string(), channels, 48000, error)) {
    delete source;
    return false;
  }

  constexpr int kBlockFrames = 4096;
  std::vector<double> buffer(static_cast<std::size_t>(kBlockFrames) * channels);
  std::int64_t written = 0;

  double time = startOffset;
  const double playrate = variation.playrate > 0 ? variation.playrate : 1;
  bool retriedLoop = false;

  while (written < totalFrames) {
    const int frames = static_cast<int>(
        std::min<std::int64_t>(kBlockFrames, totalFrames - written));

    // A muted pool item stays in the bank and selection pool but exports as
    // silence. Removing it is an explicit authoring action.
    if (variation.muted) {
      std::fill(buffer.begin(), buffer.end(), 0.0);
      if (!writer.writeFrames(buffer.data(), static_cast<std::size_t>(frames),
                              error)) {
        delete source;
        return false;
      }
      written += frames;
      continue;
    }

    PCM_source_transfer_t block{};
    block.time_s = time;
    block.samplerate = 48000;
    block.nch = channels;
    block.length = frames;
    block.samples = buffer.data();
    block.samples_out = 0;

    source->GetSamples(&block);
    if (block.samples_out <= 0) {
      if (variation.loop && !retriedLoop) {
        time = startOffset;
        retriedLoop = true;
        continue;
      }
      break;
    }
    retriedLoop = false;

    if (variation.fadeInSec > 0 || variation.fadeOutSec > 0) {
      const double totalDuration =
          static_cast<double>(totalFrames) / 48000.0;
      for (int frame = 0; frame < block.samples_out; frame += 1) {
        const double position =
            static_cast<double>(written + frame) / 48000.0;
        const double fade = itemFadeGain(
            position, totalDuration, variation.fadeInSec,
            variation.fadeOutSec, variation.fadeInShape,
            variation.fadeOutShape);
        for (int channel = 0; channel < channels; channel += 1) {
          buffer[static_cast<std::size_t>(frame) * channels +
                 static_cast<std::size_t>(channel)] *= fade;
        }
      }
    }

    if (!writer.writeFrames(buffer.data(), static_cast<std::size_t>(block.samples_out),
                            error)) {
      delete source;
      return false;
    }

    written += block.samples_out;
    time += static_cast<double>(block.samples_out) / 48000.0 * playrate;
    if (variation.loop && time >= sourceLength) time = startOffset;
  }

  delete source;

  if (!writer.close(error)) return false;
  if (written == 0) {
    error = "\"" + variation.name + "\" produced no audio";
    return false;
  }
  if (totalFrames - written > 1) {
    warning = "\"" + variation.name + "\" ended before its requested duration; staged " +
              std::to_string(written) + " of " + std::to_string(totalFrames) +
              " frames";
  }

  exporting::WavInfo info;
  return exporting::verifyWav(output.string(), channels, 48000, info, error);
}

std::string takeSourcePath(MediaItem_Take* take) {
  if (take == nullptr || GetMediaItemTake_Source == nullptr ||
      GetMediaSourceFileName == nullptr) {
    return {};
  }
  PCM_source* source = GetMediaItemTake_Source(take);
  if (source == nullptr) return {};
  char buffer[2048] = {};
  GetMediaSourceFileName(source, buffer, static_cast<int>(sizeof(buffer)));
  return std::string(buffer);
}

bool applyFxActionAvailable(std::string& error) {
  if (kbd_getTextFromCmd == nullptr) return true;
  const char* text = kbd_getTextFromCmd(40209, nullptr);
  if (text == nullptr ||
      std::string(text).find("Apply track/take FX") == std::string::npos) {
    error =
        "REAPER action 40209 is not \"Apply track/take FX to items\"; FX baking "
        "is unavailable on this build";
    return false;
  }
  return true;
}

/**
 * Bake REAPER FX with the stock "Apply track/take FX to items as new take"
 * action, stage the resulting take, then undo the action so the project is
 * left untouched.
 */
bool stageFxVariation(const layout::LayoutVariation& variation,
                      const std::filesystem::path& output, std::string& error,
                      std::string& warning) {
  if (variation.item == nullptr) {
    error = "\"" + variation.name + "\" has no REAPER item for FX baking";
    return false;
  }
  if (Main_OnCommand == nullptr || Undo_BeginBlock2 == nullptr ||
      Undo_EndBlock2 == nullptr || Undo_DoUndo2 == nullptr ||
      CountSelectedMediaItems == nullptr || GetSelectedMediaItem == nullptr ||
      SetMediaItemSelected == nullptr) {
    error = "this REAPER build is missing the FX-baking APIs";
    return false;
  }
  if (!applyFxActionAvailable(error)) return false;

  MediaItem* item = static_cast<MediaItem*>(variation.item);

  std::vector<MediaItem*> previousSelection;
  const int selectedCount = CountSelectedMediaItems(nullptr);
  for (int index = 0; index < selectedCount; index += 1) {
    MediaItem* selected = GetSelectedMediaItem(nullptr, index);
    if (selected != nullptr) previousSelection.push_back(selected);
  }
  for (MediaItem* selected : previousSelection) SetMediaItemSelected(selected, false);
  SetMediaItemSelected(item, true);

  const std::string originalAudio = variation.audio;

  Undo_BeginBlock2(nullptr);

  // Apply FX keeps item/take volume, pan and pitch, so the bake carries the
  // designer's fixed trims. Only track fader/pan become layer bank gain/pan.
  Main_OnCommand(40209, 0);

  MediaItem_Take* bakedTake = GetActiveTake != nullptr ? GetActiveTake(item) : nullptr;
  const std::string bakedSource = takeSourcePath(bakedTake);

  bool ok = false;
  if (bakedSource.empty() || bakedSource == originalAudio) {
    error = "REAPER did not create a baked take for \"" + variation.name + "\"";
  } else {
    const std::uint64_t frames = exporting::outputFrameCount(
        variation.length, variation.sourceLength, variation.startOffset,
        variation.loop, 48000);
    if (frames == 0) {
      error = "\"" + variation.name + "\" has no frames to bake";
    } else {
      layout::LayoutVariation baked;
      baked.audio = bakedSource;
      baked.name = variation.name;
      baked.length = static_cast<double>(frames) / 48000.0;
      baked.loop = false;
      baked.startOffset = 0;
      baked.playrate = 1;
      baked.muted = variation.muted;
      baked.fadeInSec = variation.fadeInSec;
      baked.fadeOutSec = variation.fadeOutSec;
      baked.fadeInShape = variation.fadeInShape;
      baked.fadeOutShape = variation.fadeOutShape;
      ok = renderVariation(baked, output, error, warning);
    }
  }

  Undo_EndBlock2(nullptr, "Sprout: bake FX", -1);
  const int undone = Undo_DoUndo2(nullptr);
  if (undone == 0 && ok) {
    ok = false;
    error = "baked \"" + variation.name +
            "\" but could not undo the temporary FX apply; use REAPER undo";
  }
  if (UpdateArrange != nullptr) UpdateArrange();

  SetMediaItemSelected(item, false);
  for (MediaItem* selected : previousSelection) SetMediaItemSelected(selected, true);

  return ok;
}

}  // namespace

std::string targetCapabilitiesPath() {
  std::string stored;
  for (const char* name : {"SPROUT_RUNTIME_PROFILE", "SPROUT_VALIDATION_TARGET",
                           "SPROUT_TARGET_CAPABILITIES"}) {
    if (const char* environment = std::getenv(name)) {
      if (environment[0] != '\0') {
        stored = environment;
        break;
      }
    }
  }

  if (stored.empty()) {
    for (const std::filesystem::path& config :
         {runtimeProfileConfigPath(), legacyProfileConfigPath(),
          olderProfileConfigPath()}) {
      if (config.empty()) continue;
      std::ifstream stream(config);
      if (!stream) continue;
      std::string line;
      std::getline(stream, line);
      stored = trimText(line);
      if (!stored.empty()) break;
    }
  }
  if (stored.empty()) return {};
  return resolveUserPath(stored).string();
}

ValidationTarget currentValidationTarget() {
  ValidationTarget target;
  target.path = targetCapabilitiesPath();
  if (target.path.empty()) return target;
  target.configured = true;
  target.loaded = providers::loadCapabilitiesFile(
      target.path, target.capabilities, target.error);
  return target;
}

std::string runtimeProfilesDirectory() {
  const std::filesystem::path directory = sproutUserDirectory();
  return directory.empty() ? std::string{}
                           : (directory / "runtime-profiles").string();
}

std::vector<RuntimeProfileEntry> discoverRuntimeProfiles() {
  std::vector<RuntimeProfileEntry> entries;
  const std::filesystem::path directory = sproutUserDirectory();
  if (directory.empty()) return entries;

  const std::filesystem::path profiles = directory / "runtime-profiles";
  std::error_code code;
  for (std::filesystem::directory_iterator entry(profiles, code), end;
       !code && entry != end; entry.increment(code)) {
    std::error_code entryCode;
    if (!entry->is_regular_file(entryCode) || entryCode) continue;
    if (entry->path().extension() != ".json") continue;

    RuntimeProfileEntry profile;
    profile.path = std::filesystem::absolute(entry->path(), entryCode).string();
    profile.name = entry->path().stem().string();
    profile.kind = "runtime";

    providers::Capabilities capabilities;
    std::string error;
    if (providers::loadCapabilitiesFile(entry->path(), capabilities, error)) {
      profile.valid = true;
      if (!capabilities.name.empty()) profile.name = capabilities.name;
      if (!capabilities.kind.empty()) profile.kind = capabilities.kind;
    } else {
      profile.error = error;
    }
    entries.push_back(std::move(profile));
  }

  std::sort(entries.begin(), entries.end(),
            [](const RuntimeProfileEntry& left, const RuntimeProfileEntry& right) {
              if (left.name != right.name) return left.name < right.name;
              return left.path < right.path;
            });
  return entries;
}

bool runtimeProfileFromEnvironment() {
  for (const char* name : {"SPROUT_RUNTIME_PROFILE", "SPROUT_VALIDATION_TARGET",
                           "SPROUT_TARGET_CAPABILITIES"}) {
    const char* environment = std::getenv(name);
    if (environment != nullptr && environment[0] != '\0') return true;
  }
  return false;
}

bool setRuntimeProfilePath(const std::string& path, std::string& error) {
  error.clear();
  if (path.empty()) {
    for (const std::filesystem::path& config :
         {runtimeProfileConfigPath(), legacyProfileConfigPath(),
          olderProfileConfigPath()}) {
      if (config.empty()) continue;
      std::error_code code;
      std::filesystem::remove(config, code);
    }
    return true;
  }

  std::vector<std::string> tried;
  const std::filesystem::path resolved = resolveUserPath(path, &tried);
  std::error_code code;
  if (!std::filesystem::is_regular_file(resolved, code)) {
    error = "Runtime profile not found: " + resolved.string();
    return false;
  }
  providers::Capabilities capabilities;
  std::string loadError;
  if (!providers::loadCapabilitiesFile(resolved, capabilities, loadError)) {
    error = "Invalid runtime profile: " + loadError;
    return false;
  }

  const std::filesystem::path config = runtimeProfileConfigPath();
  if (config.empty()) {
    error = "No per-user Sprout directory for the runtime profile.";
    return false;
  }
  std::filesystem::create_directories(config.parent_path(), code);
  std::ofstream stream(config, std::ios::trunc);
  if (!stream) {
    error = "Could not write " + config.string();
    return false;
  }
  stream << resolved.string() << '\n';
  if (!stream) {
    error = "Failed while writing " + config.string();
    return false;
  }
  return true;
}

bool standardFxSupported(const ValidationTarget& target,
                         const std::string& type) {
  if (!target.configured || !target.loaded) return true;
  return std::find(target.capabilities.standardFx.begin(),
                   target.capabilities.standardFx.end(),
                   type) != target.capabilities.standardFx.end();
}

bool providerSupported(const ValidationTarget& target,
                       const providers::Provider& provider) {
  if (!target.configured || !target.loaded) return true;
  for (const auto& entry : target.capabilities.providers) {
    if (entry.id == provider.id && entry.version == provider.version &&
        entry.hash == provider.hash) {
      return true;
    }
  }
  return false;
}

ExportResult setTargetCapabilitiesInteractive() {
  const std::string current = targetCapabilitiesPath();
  const std::filesystem::path config = runtimeProfileConfigPath();

  const auto clearProfile = [&]() -> ExportResult {
    for (const std::filesystem::path& path :
         {runtimeProfileConfigPath(), legacyProfileConfigPath(),
          olderProfileConfigPath()}) {
      if (path.empty()) continue;
      std::error_code code;
      std::filesystem::remove(path, code);
    }
    return {true, "Sprout: runtime profile cleared."};
  };

  const auto saveProfile = [&](const std::string& path) -> ExportResult {
    if (config.empty()) {
      return {false,
              "Sprout: no per-user Sprout directory for the runtime profile."};
    }
    std::error_code code;
    std::filesystem::create_directories(config.parent_path(), code);
    std::ofstream stream(config, std::ios::trunc);
    if (!stream) {
      return {false, "Sprout: could not write " + config.string()};
    }
    stream << path << '\n';
    if (!stream) {
      return {false, "Sprout: failed while writing " + config.string()};
    }
    return {true, "Sprout: runtime profile set to " + path + "."};
  };

  const auto chooseFile = [&]() -> ExportResult {
    if (GetUserInputs == nullptr) {
      return {false, "Sprout: this REAPER build has no input dialog."};
    }
    char buffer[2048] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", current.c_str());
    if (!GetUserInputs("Sprout: Runtime profile", 1,
                       "Capabilities JSON path (empty clears)", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return {true, "Sprout: runtime profile unchanged."};
    }
    const std::string input = stripQuotes(buffer);
    if (input.empty()) return clearProfile();

    std::vector<std::string> tried;
    const std::filesystem::path resolved = resolveUserPath(input, &tried);
    std::error_code code;
    if (!std::filesystem::is_regular_file(resolved, code)) {
      std::string message =
          "Sprout: runtime profile not found: " + resolved.string();
      if (!tried.empty()) {
        message += " (tried ";
        for (std::size_t index = 0; index < tried.size(); index += 1) {
          if (index > 0) message += ", ";
          message += tried[index];
        }
        message += ")";
      }
      return {false, message};
    }
    return saveProfile(resolved.string());
  };

  const std::vector<RuntimeProfileEntry> profiles = discoverRuntimeProfiles();
  constexpr int kNone = 1;
  constexpr int kChooseFile = 9000;
  constexpr int kCurrent = 9001;

  std::vector<menu_picker::Entry> entries;
  menu_picker::Entry header;
  header.enabled = false;
  header.label = "Runtime profile";
  entries.push_back(header);

  menu_picker::Entry none;
  none.id = kNone;
  none.label = "None (engine-agnostic)";
  none.checked = current.empty();
  entries.push_back(none);

  menu_picker::Entry separator;
  separator.separator = true;
  entries.push_back(separator);

  if (profiles.empty()) {
    menu_picker::Entry empty;
    empty.enabled = false;
    empty.label = "No profiles in " + runtimeProfilesDirectory();
    entries.push_back(empty);
  }

  bool currentListed = false;
  for (std::size_t index = 0; index < profiles.size(); index += 1) {
    const RuntimeProfileEntry& profile = profiles[index];
    menu_picker::Entry entry;
    entry.id = static_cast<int>(index + 2);
    entry.enabled = profile.valid;
    entry.checked = !current.empty() && profile.path == current;
    entry.label = profile.name + (profile.kind.empty() ? "" : " [" + profile.kind + "]");
    if (!profile.valid) {
      entry.label += " [invalid]";
    }
    if (entry.checked) currentListed = true;
    entries.push_back(entry);
  }

  if (!current.empty() && !currentListed) {
    menu_picker::Entry currentEntry;
    currentEntry.id = kCurrent;
    currentEntry.checked = true;
    currentEntry.label = "Current: " + current;
    entries.push_back(currentEntry);
  }

  menu_picker::Entry separator2;
  separator2.separator = true;
  entries.push_back(separator2);

  menu_picker::Entry choose;
  choose.id = kChooseFile;
  choose.label = "Choose file...";
  entries.push_back(choose);

  const int action = menu_picker::choose("Sprout: Runtime profile", entries);
  if (action < 0 || action == kCurrent) {
    return {true, "Sprout: runtime profile unchanged."};
  }
  if (action == kNone) return clearProfile();
  if (action == kChooseFile) return chooseFile();

  const std::size_t index = static_cast<std::size_t>(action - 2);
  if (index >= profiles.size()) {
    return {true, "Sprout: runtime profile unchanged."};
  }
  if (!profiles[index].valid) {
    return {false, "Sprout: invalid runtime profile: " + profiles[index].error};
  }
  return saveProfile(profiles[index].path);
}

StagingResult stageBank(const layout::ProjectLayout& projectLayout, int bankOrdinal,
                        const std::filesystem::path& root) {
  if (bankOrdinal < 0 || bankOrdinal >= static_cast<int>(projectLayout.banks.size())) {
    return {false, "Sprout: could not find the bank to render."};
  }

  const layout::LayoutBank& bank = projectLayout.banks[static_cast<std::size_t>(bankOrdinal)];
  const std::filesystem::path bankDirectory = root / bank.slug;

  exporting::BankReport stats;
  stats.slug = bank.slug;
  stats.name = bank.name;
  stats.events = static_cast<int>(bank.events.size());
  for (const auto& event : bank.events) {
    if (event.type == "timeline") {
      stats.timelineEvents += 1;
    } else {
      stats.actionEvents += 1;
    }
    stats.segments += static_cast<int>(event.segments.size());
    stats.layers += static_cast<int>(event.layers.size());
    for (const auto& layer : event.layers) {
      stats.variations += static_cast<int>(layer.variations.size());
    }
    for (const auto& group : event.groups) {
      stats.layers += static_cast<int>(group.layers.size());
      for (const auto& layer : group.layers) {
        stats.variations += static_cast<int>(layer.variations.size());
      }
    }
  }
  stats.voiceBudget = stats.events * 8;

  std::error_code errorCode;
  std::filesystem::remove_all(bankDirectory, errorCode);
  std::filesystem::create_directories(bankDirectory / "audio", errorCode);
  if (errorCode) {
    return {false, "Sprout: could not create " + bankDirectory.string() + ": " +
                       errorCode.message()};
  }

  int rendered = 0;
  int deduped = 0;
  int fxBaked = 0;
  std::uint64_t bytes = 0;
  std::map<std::string, std::string> staged;
  std::map<std::string, std::string> variationAudio;
  std::set<std::string> outputNames;
  std::string firstWarning;
  std::string error;

  const auto renderLayer = [&](const layout::LayoutEvent& event,
                               const layout::LayoutLayer& layer) -> bool {
    for (const auto& variation : layer.variations) {
      const std::string relative =
          exporting::audioFileName(event.slug, layer.slug, variation.slug);
      const std::string variationKey =
          event.slug + "__" + layer.slug + "__" + variation.slug;
      if (!outputNames.insert(relative).second) {
        error = "two variations would write " + relative;
        return false;
      }

      const std::string hash = exporting::hashFile(variation.audio);
      if (hash.empty()) {
        error = "could not hash " + variation.audio;
        return false;
      }

      // Only layer-track and take FX are baked into the bounce. Group/event
      // folder FX are declarative bank FX written to the manifest, so the audio
      // stays dry (EXP-31). Bank-folder FX block export during layout detection.
      const bool hasLocalFx = layer.trackFxCount > 0 || variation.takeFxCount > 0;
      std::ostringstream key;
      key << hash << ':' << (hasLocalFx ? layer.id : std::string()) << ':'
          << (hasLocalFx ? variation.id : std::string()) << ':'
          << std::setprecision(17) << variation.startOffset << ':'
          << variation.length << ':' << variation.playrate;
      const auto existing = staged.find(key.str());
      if (existing != staged.end()) {
        deduped += 1;
        stats.dedupedFiles += 1;
        const std::uint64_t duplicateSize =
            std::filesystem::file_size(bankDirectory / existing->second, errorCode);
        if (!errorCode) stats.dedupedBytes += duplicateSize;
        variationAudio[variationKey] = existing->second;
        continue;
      }

      const std::filesystem::path output = bankDirectory / relative;
      std::string warning;
      bool stagedOk = false;
      if (hasLocalFx) {
        stagedOk = stageFxVariation(variation, output, error, warning);
      } else {
        stagedOk = renderVariation(variation, output, error, warning);
      }
      if (!stagedOk) return false;
      if (!warning.empty() && firstWarning.empty()) firstWarning = warning;

      staged[key.str()] = relative;
      variationAudio[variationKey] = relative;
      rendered += 1;
      if (hasLocalFx) {
        fxBaked += 1;
        stats.fxBaked += 1;
      }

      const std::uint64_t size = std::filesystem::file_size(output, errorCode);
      if (!errorCode) {
        bytes += size;
        stats.bytes += size;
      }
    }
    return true;
  };

  for (const auto& event : bank.events) {
    for (const auto& layer : event.layers) {
      if (!renderLayer(event, layer)) return {false, "Sprout: " + error};
    }
    for (const auto& group : event.groups) {
      for (const auto& layer : group.layers) {
        if (!renderLayer(event, layer)) return {false, "Sprout: " + error};
      }
    }
  }

  exporting::writeStagingReport(bankDirectory, bank, variationAudio);

  const providers::Catalog providerCatalog =
      providers::scan(providers::defaultDirectories());
  std::map<std::string, exporting::ProviderRequirement> providerRequirements;
  for (const auto& entry : providerCatalog.providers) {
    providerRequirements[entry.first] = {entry.second.version,
                                         entry.second.hash};
  }

  exporting::ManifestOptions manifestOptions;
  manifestOptions.providers = &providerRequirements;
  manifestOptions.targetCapabilitiesPath = targetCapabilitiesPath();
  std::vector<std::string> providerWarnings;
  manifestOptions.warnings = &providerWarnings;

  if (!exporting::writeBankManifest(bank, bankDirectory, variationAudio, error,
                                    manifestOptions)) {
    return {false, "Sprout: " + error};
  }

  const std::uint64_t manifestSize =
      std::filesystem::file_size(bankDirectory / "bank.json", errorCode);
  if (!errorCode) stats.bytes += manifestSize;
  const std::uint64_t requirementsSize =
      std::filesystem::file_size(bankDirectory / "requirements.json", errorCode);
  if (!errorCode) stats.bytes += requirementsSize;
  stats.warning = firstWarning;
  for (const auto& warning : providerWarnings) {
    if (!stats.warning.empty()) stats.warning += "; ";
    stats.warning += warning;
  }

  std::string message = "Sprout: staged \"" + bank.name + "\" to " +
                        bankDirectory.string() + " (" + std::to_string(rendered) +
                        " file(s), " + std::to_string(deduped) + " deduped, " +
                        std::to_string(bytes) + " bytes).";
  if (fxBaked > 0) {
    message += " " + std::to_string(fxBaked) +
               " variation(s) baked through REAPER FX.";
  }
  if (!firstWarning.empty()) message += " " + firstWarning + ".";
  return {true, message, stats};
}

StagingResult renderSelectedBankToStaging() {
  if (CountTracks == nullptr || GetTrack == nullptr ||
      GetMediaTrackInfo_Value == nullptr || GetSetMediaTrackInfo_String == nullptr ||
      PCM_Source_CreateFromFile == nullptr) {
    return {false, "Sprout: this REAPER build is missing export APIs."};
  }

  const authoring::CreationResult prepared = authoring::prepareStableIds();
  if (!prepared.ok) return {false, "Sprout: " + prepared.message};

  const layout::ProjectLayout projectLayout = detectReaperLayout();
  if (!projectLayout.errors.empty()) {
    std::string message =
        "Sprout: fix the layout before rendering (run Sprout: Inspect layout): ";
    const std::size_t shown =
        std::min<std::size_t>(projectLayout.errors.size(), 3);
    for (std::size_t index = 0; index < shown; index += 1) {
      if (index > 0) message += "; ";
      message += projectLayout.errors[index];
    }
    if (projectLayout.errors.size() > shown) message += "; ...";
    return {false, message};
  }
  if (projectLayout.banks.empty()) {
    return {false, "Sprout: no banks found. Create a bank first."};
  }

  const int bankOrdinal = selectedBankOrdinal(projectLayout);
  if (bankOrdinal < 0 || bankOrdinal >= static_cast<int>(projectLayout.banks.size())) {
    return {false, "Sprout: could not find the bank to render."};
  }

  return stageBank(projectLayout, bankOrdinal, stagingRoot());
}

namespace {

ExportResult publishSelectedBanks(const layout::ProjectLayout& projectLayout,
                                  const std::vector<std::string>& selected,
                                  const std::filesystem::path& destinationRoot) {
  std::vector<int> ordinals;
  ordinals.reserve(selected.size());
  for (const auto& slug : selected) {
    int ordinal = -1;
    for (std::size_t index = 0; index < projectLayout.banks.size(); index += 1) {
      if (projectLayout.banks[index].slug == slug) {
        ordinal = static_cast<int>(index);
        break;
      }
    }
    if (ordinal < 0) {
      return {false, "Sprout: could not find bank \"" + slug + "\"; nothing written."};
    }
    ordinals.push_back(ordinal);
  }

  const std::filesystem::path staging = stagingRoot();
  std::vector<exporting::BankReport> reports;
  reports.reserve(selected.size());
  for (std::size_t index = 0; index < selected.size(); index += 1) {
    const StagingResult staged = stageBank(projectLayout, ordinals[index], staging);
    if (!staged.ok) {
      return {false, staged.message + " Nothing was published."};
    }
    reports.push_back(staged.stats);
  }

  std::string validationError;
  if (!exporting::validateStagedSet(staging, selected, validationError)) {
    return {false, "Sprout: export blocked: " + validationError +
                       ". Nothing was published."};
  }

  std::string publishError;
  if (!exporting::publishStagedSet(staging, destinationRoot, selected, publishError)) {
    return {false, "Sprout: " + publishError};
  }

  const exporting::CrossBankDuplication duplication =
      exporting::measureCrossBankDuplication(staging, selected);

  std::string reportPath;
  std::string reportError;
  std::string message =
      "Sprout: exported " + std::to_string(selected.size()) + " bank(s) to " +
      destinationRoot.string() + " as WAV audio. Manifest and WAV validation passed.";
  if (exporting::writeExportReport(destinationRoot, reports, projectLayout.warnings,
                                   SPROUT_VERSION, duplication, reportPath,
                                   reportError)) {
    message += " Report: " + reportPath + ".";
  } else {
    message += " The export report could not be written: " + reportError + ".";
  }
  if (duplication.duplicateCopies > 0) {
    message += " Cross-bank duplication: " +
               std::to_string(duplication.duplicateCopies) + " extra audio copy/copies.";
  }
  return {true, message};
}

}  // namespace

std::string defaultExportDestination() {
  return defaultExportRoot().string();
}

bool chooseExportDestinationPath(std::string& destination) {
  return chooseExportDestination("Sprout: choose export destination",
                                 destination);
}

ExportResult exportBanks(const ExportRequest& request) {
  if (request.destination.empty()) {
    return {false, "Sprout: choose an export destination."};
  }

  const authoring::CreationResult prepared = authoring::prepareStableIds();
  if (!prepared.ok) return {false, "Sprout: " + prepared.message};

  const layout::ProjectLayout projectLayout = detectReaperLayout();
  if (!projectLayout.errors.empty()) {
    return {false, "Sprout: fix the layout before exporting (run Inspect layout): " +
                       projectLayout.errors.front()};
  }
  if (projectLayout.banks.empty()) {
    return {false, "Sprout: no banks found. Create a bank first."};
  }

  std::vector<exporting::BankChoice> choices;
  for (const auto& bank : projectLayout.banks) {
    choices.push_back({bank.slug, bank.name});
  }
  std::string selection;
  for (const auto& slug : request.banks) {
    if (!selection.empty()) selection += ",";
    selection += slug;
  }

  std::string selectionError;
  const std::vector<std::string> selected =
      exporting::selectBanks(selection, choices, selectionError);
  if (!selectionError.empty()) {
    return {false, "Sprout: " + selectionError + "; nothing written."};
  }
  std::set<std::string> selectedSlugs;
  for (const auto& slug : selected) {
    if (!selectedSlugs.insert(slug).second) {
      return {false, "Sprout: bank slug collision on \"" + slug +
                         "\"; rename one bank and try again. Nothing written."};
    }
  }

  const std::filesystem::path destinationRoot(request.destination);
  const std::vector<exporting::ExportConflict> conflicts =
      exporting::findConflicts(destinationRoot, selected);
  if (!conflicts.empty() && !request.overwrite) {
    std::string message =
        "Sprout: existing bundle directories were found and overwrite is off; "
        "nothing written:\n";
    for (std::size_t index = 0; index < conflicts.size() && index < 10; index += 1) {
      message += "  " + conflicts[index].destination.string() + "\n";
    }
    message += "Enable overwrite to replace only the Sprout audio in those directories.";
    return {false, message};
  }

  return publishSelectedBanks(projectLayout, selected, destinationRoot);
}

ExportResult exportBanksInteractive() {
  if (GetUserInputs == nullptr || ShowMessageBox == nullptr) {
    return {false, "Sprout: this REAPER build is missing the dialog APIs."};
  }

  const authoring::CreationResult prepared = authoring::prepareStableIds();
  if (!prepared.ok) return {false, "Sprout: " + prepared.message};

  const layout::ProjectLayout projectLayout = detectReaperLayout();
  if (!projectLayout.errors.empty()) {
    return {false, "Sprout: fix the layout before exporting (run Inspect layout): " +
                       projectLayout.errors.front()};
  }
  if (projectLayout.banks.empty()) {
    return {false, "Sprout: no banks found. Create a bank first."};
  }

  std::vector<exporting::BankChoice> choices;
  std::string defaultSelection;
  for (const auto& bank : projectLayout.banks) {
    choices.push_back({bank.slug, bank.name});
    if (!defaultSelection.empty()) defaultSelection += ",";
    defaultSelection += bank.slug;
  }

  char values[4096] = {};
  const std::string initial = defaultSelection + ",wav,no";
  std::snprintf(values, sizeof(values), "%s", initial.c_str());
  const std::string captions =
      "Banks (empty = all - slugs),Format (wav),Overwrite existing (yes/no)";
  if (!GetUserInputs("Sprout: Export banks", 3, captions.c_str(), values,
                     static_cast<int>(sizeof(values)))) {
    return {true, "Sprout: export cancelled; nothing written."};
  }

  const std::string input(values);
  std::vector<std::string> fields;
  std::size_t begin = 0;
  while (begin <= input.size()) {
    const std::size_t separator = input.find(',', begin);
    fields.push_back(input.substr(begin, separator == std::string::npos
                                             ? std::string::npos
                                             : separator - begin));
    if (separator == std::string::npos) break;
    begin = separator + 1;
  }
  if (fields.size() < 3) {
    return {false, "Sprout: the export dialog returned an unexpected value."};
  }

  const auto trim = [](const std::string& value) {
    std::size_t first = 0;
    while (first < value.size() &&
           std::isspace(static_cast<unsigned char>(value[first]))) {
      first += 1;
    }
    std::size_t last = value.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(value[last - 1]))) {
      last -= 1;
    }
    return value.substr(first, last - first);
  };
  const auto lower = [](std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    return value;
  };

  const std::string bankSelection = trim(fields[0]);
  const std::string format = lower(trim(fields[1]));
  const std::string overwrite = lower(trim(fields[2]));

  if (!format.empty() && format != "wav") {
    return {false, "Sprout: only wav export is implemented in this slice; choose wav."};
  }

  std::string selectionError;
  const std::vector<std::string> selected =
      exporting::selectBanks(bankSelection, choices, selectionError);
  if (!selectionError.empty()) {
    return {false, "Sprout: " + selectionError + "; nothing written."};
  }

  std::set<std::string> selectedSlugs;
  for (const auto& slug : selected) {
    if (!selectedSlugs.insert(slug).second) {
      return {false, "Sprout: bank slug collision on \"" + slug +
                         "\"; rename one bank and try again. Nothing written."};
    }
  }

  std::string destinationText;
  if (!chooseExportDestination("Sprout: choose export destination", destinationText)) {
    return {true, "Sprout: export cancelled; nothing written."};
  }
  const std::filesystem::path destinationRoot(destinationText);

  const std::vector<exporting::ExportConflict> conflicts =
      exporting::findConflicts(destinationRoot, selected);

  if (!conflicts.empty() && overwrite != "yes" && overwrite != "true" &&
      overwrite != "1") {
    std::string message =
        "Sprout: existing bundle directories were found and overwrite is off; "
        "nothing written:\n";
    for (std::size_t index = 0; index < conflicts.size() && index < 10; index += 1) {
      message += "  " + conflicts[index].destination.string() + "\n";
    }
    message += "Run the export again and set overwrite to yes to replace only the "
               "Sprout audio in those directories.";
    return {true, message};
  }

  if (!conflicts.empty()) {
    std::string message =
        "Replace the Sprout audio in these directories?\n\nUnrelated files will be "
        "kept.\n\n";
    for (std::size_t index = 0; index < conflicts.size() && index < 10; index += 1) {
      message += "  " + conflicts[index].destination.string() + "\n";
    }
    if (ShowMessageBox(message.c_str(), "Sprout: confirm overwrite", 4) != 6) {
      return {true, "Sprout: export cancelled; nothing written."};
    }
  }

  return publishSelectedBanks(projectLayout, selected, destinationRoot);
}

}  // namespace sprout::exporter

#include "export_reaper.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "authoring.h"
#include "export/wav.h"
#include "layout/layout.h"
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
  const double savedItemVolume =
      GetMediaItemInfo_Value != nullptr ? GetMediaItemInfo_Value(item, "D_VOL") : 1.0;
  MediaItem_Take* originalTake = GetActiveTake != nullptr ? GetActiveTake(item) : nullptr;
  const double savedTakeVolume =
      originalTake != nullptr && GetMediaItemTakeInfo_Value != nullptr
          ? GetMediaItemTakeInfo_Value(originalTake, "D_VOL")
          : 1.0;
  const double savedTakePan =
      originalTake != nullptr && GetMediaItemTakeInfo_Value != nullptr
          ? GetMediaItemTakeInfo_Value(originalTake, "D_PAN")
          : 0.0;

  Undo_BeginBlock2(nullptr);

  // Apply FX includes item gain; the bank carries that as layer/variation gain,
  // so neutralise both item and take gain for the temporary bake.
  if (SetMediaItemInfo_Value != nullptr) {
    SetMediaItemInfo_Value(item, "D_VOL", 1.0);
  }
  if (originalTake != nullptr && SetMediaItemTakeInfo_Value != nullptr) {
    SetMediaItemTakeInfo_Value(originalTake, "D_VOL", 1.0);
    SetMediaItemTakeInfo_Value(originalTake, "D_PAN", 0.0);
  }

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

  // Undo normally restores these; patch them if a nested undo only reverted the
  // apply-FX step.
  if (GetMediaItemInfo_Value != nullptr && SetMediaItemInfo_Value != nullptr) {
    const double current = GetMediaItemInfo_Value(item, "D_VOL");
    if (std::fabs(current - savedItemVolume) > 1e-9) {
      SetMediaItemInfo_Value(item, "D_VOL", savedItemVolume);
    }
  }
  MediaItem_Take* restoredTake = GetActiveTake != nullptr ? GetActiveTake(item) : nullptr;
  if (restoredTake != nullptr && GetMediaItemTakeInfo_Value != nullptr &&
      SetMediaItemTakeInfo_Value != nullptr) {
    const double currentVolume = GetMediaItemTakeInfo_Value(restoredTake, "D_VOL");
    if (std::fabs(currentVolume - savedTakeVolume) > 1e-9) {
      SetMediaItemTakeInfo_Value(restoredTake, "D_VOL", savedTakeVolume);
    }
    const double currentPan = GetMediaItemTakeInfo_Value(restoredTake, "D_PAN");
    if (std::fabs(currentPan - savedTakePan) > 1e-9) {
      SetMediaItemTakeInfo_Value(restoredTake, "D_PAN", savedTakePan);
    }
  }

  SetMediaItemSelected(item, false);
  for (MediaItem* selected : previousSelection) SetMediaItemSelected(selected, true);

  return ok;
}

struct SavedTrackState {
  MediaTrack* track = nullptr;
  double volume = 1;
  double pan = 0;
};

void saveTrackState(MediaTrack* track, std::vector<SavedTrackState>& states) {
  if (track == nullptr || GetMediaTrackInfo_Value == nullptr ||
      SetMediaTrackInfo_Value == nullptr) {
    return;
  }
  SavedTrackState state;
  state.track = track;
  state.volume = GetMediaTrackInfo_Value(track, "D_VOL");
  state.pan = GetMediaTrackInfo_Value(track, "D_PAN");
  states.push_back(state);
  SetMediaTrackInfo_Value(track, "D_VOL", 1.0);
  SetMediaTrackInfo_Value(track, "D_PAN", 0.0);
}

void restoreTrackStates(const std::vector<SavedTrackState>& states) {
  if (SetMediaTrackInfo_Value == nullptr) return;
  for (const auto& state : states) {
    SetMediaTrackInfo_Value(state.track, "D_VOL", state.volume);
    SetMediaTrackInfo_Value(state.track, "D_PAN", state.pan);
  }
}

struct SavedRenderSettings {
  double settings = 0;
  double bounds = 1;
  double channels = 2;
  double sampleRate = 0;
  double tailFlag = 0;
  double tailMs = 0;
  double addToProject = 0;
  double dither = 0;
  double normalize = 0;
  std::string file;
  std::string pattern;
  std::string format;
  bool hasFile = false;
  bool hasPattern = false;
  bool hasFormat = false;
};

SavedRenderSettings saveRenderSettings() {
  SavedRenderSettings saved;
  if (GetSetProjectInfo != nullptr) {
    saved.settings = GetSetProjectInfo(nullptr, "RENDER_SETTINGS", 0, false);
    saved.bounds = GetSetProjectInfo(nullptr, "RENDER_BOUNDSFLAG", 0, false);
    saved.channels = GetSetProjectInfo(nullptr, "RENDER_CHANNELS", 0, false);
    saved.sampleRate = GetSetProjectInfo(nullptr, "RENDER_SRATE", 0, false);
    saved.tailFlag = GetSetProjectInfo(nullptr, "RENDER_TAILFLAG", 0, false);
    saved.tailMs = GetSetProjectInfo(nullptr, "RENDER_TAILMS", 0, false);
    saved.addToProject = GetSetProjectInfo(nullptr, "RENDER_ADDTOPROJ", 0, false);
    saved.dither = GetSetProjectInfo(nullptr, "RENDER_DITHER", 0, false);
    saved.normalize = GetSetProjectInfo(nullptr, "RENDER_NORMALIZE", 0, false);
  }
  if (GetSetProjectInfo_String != nullptr) {
    char buffer[4096] = {};
    if (GetSetProjectInfo_String(nullptr, "RENDER_FILE", buffer, false)) {
      saved.file = buffer;
      saved.hasFile = true;
    }
    if (GetSetProjectInfo_String(nullptr, "RENDER_PATTERN", buffer, false)) {
      saved.pattern = buffer;
      saved.hasPattern = true;
    }
    if (GetSetProjectInfo_String(nullptr, "RENDER_FORMAT", buffer, false)) {
      saved.format = buffer;
      saved.hasFormat = true;
    }
  }
  return saved;
}

void restoreRenderSettings(const SavedRenderSettings& saved) {
  if (GetSetProjectInfo != nullptr) {
    GetSetProjectInfo(nullptr, "RENDER_SETTINGS", saved.settings, true);
    GetSetProjectInfo(nullptr, "RENDER_BOUNDSFLAG", saved.bounds, true);
    GetSetProjectInfo(nullptr, "RENDER_CHANNELS", saved.channels, true);
    GetSetProjectInfo(nullptr, "RENDER_SRATE", saved.sampleRate, true);
    GetSetProjectInfo(nullptr, "RENDER_TAILFLAG", saved.tailFlag, true);
    GetSetProjectInfo(nullptr, "RENDER_TAILMS", saved.tailMs, true);
    GetSetProjectInfo(nullptr, "RENDER_ADDTOPROJ", saved.addToProject, true);
    GetSetProjectInfo(nullptr, "RENDER_DITHER", saved.dither, true);
    GetSetProjectInfo(nullptr, "RENDER_NORMALIZE", saved.normalize, true);
  }
  if (GetSetProjectInfo_String != nullptr) {
    const auto setString = [](const char* key, const std::string& value) {
      std::vector<char> buffer(value.begin(), value.end());
      buffer.push_back('\0');
      GetSetProjectInfo_String(nullptr, key, buffer.data(), true);
    };
    if (saved.hasFile) setString("RENDER_FILE", saved.file);
    if (saved.hasPattern) setString("RENDER_PATTERN", saved.pattern);
    if (saved.hasFormat) setString("RENDER_FORMAT", saved.format);
  }
}

/**
 * Render one item through its track and parent folders with REAPER's
 * "selected media items via master" path, bypassing master FX and neutralising
 * gain so only track/take/folder FX are baked.
 */
bool stageRenderedVariation(const layout::LayoutVariation& variation,
                            const std::filesystem::path& output, std::string& error,
                            std::string& warning) {
  if (variation.item == nullptr || Main_OnCommand == nullptr ||
      GetMasterTrack == nullptr || GetMediaItem_Track == nullptr ||
      GetParentTrack == nullptr || GetSetProjectInfo == nullptr ||
      GetSetProjectInfo_String == nullptr || CountSelectedMediaItems == nullptr ||
      GetSelectedMediaItem == nullptr || SetMediaItemSelected == nullptr) {
    error = "this REAPER build is missing the folder-FX render APIs";
    return false;
  }

  const auto logStep = [](const char* text) {
    if (ShowConsoleMsg != nullptr) {
      const std::string message = std::string("Sprout: parent-FX render: ") + text + "\n";
      ShowConsoleMsg(message.c_str());
    }
  };

  logStep("start");
  MediaItem* item = static_cast<MediaItem*>(variation.item);
  MediaTrack* track = GetMediaItem_Track(item);
  MediaTrack* master = GetMasterTrack(nullptr);
  if (TrackFX_GetCount != nullptr && TrackFX_GetCount(master) > 0) {
    error =
        "master FX are not supported for parent-folder baking; bypass or remove "
        "them first";
    return false;
  }

  std::vector<MediaItem*> previousSelection;
  const int selectedCount = CountSelectedMediaItems(nullptr);
  for (int index = 0; index < selectedCount; index += 1) {
    MediaItem* selected = GetSelectedMediaItem(nullptr, index);
    if (selected != nullptr) previousSelection.push_back(selected);
  }
  for (MediaItem* selected : previousSelection) SetMediaItemSelected(selected, false);
  SetMediaItemSelected(item, true);

  const double savedItemVolume =
      GetMediaItemInfo_Value != nullptr ? GetMediaItemInfo_Value(item, "D_VOL") : 1.0;
  MediaItem_Take* take = GetActiveTake != nullptr ? GetActiveTake(item) : nullptr;
  const double savedTakeVolume =
      take != nullptr && GetMediaItemTakeInfo_Value != nullptr
          ? GetMediaItemTakeInfo_Value(take, "D_VOL")
          : 1.0;
  const double savedTakePan =
      take != nullptr && GetMediaItemTakeInfo_Value != nullptr
          ? GetMediaItemTakeInfo_Value(take, "D_PAN")
          : 0.0;

  if (SetMediaItemInfo_Value != nullptr) {
    SetMediaItemInfo_Value(item, "D_VOL", 1.0);
  }
  if (take != nullptr && SetMediaItemTakeInfo_Value != nullptr) {
    SetMediaItemTakeInfo_Value(take, "D_VOL", 1.0);
    SetMediaItemTakeInfo_Value(take, "D_PAN", 0.0);
  }

  std::vector<SavedTrackState> trackStates;
  int depthGuard = 0;
  for (MediaTrack* current = track; current != nullptr && depthGuard < 64;
       current = GetParentTrack(current), depthGuard += 1) {
    saveTrackState(current, trackStates);
  }
  saveTrackState(master, trackStates);

  const std::filesystem::path tempDirectory =
      stagingRoot() / "_render" / variation.id;
  std::error_code code;
  std::filesystem::remove_all(tempDirectory, code);
  std::filesystem::create_directories(tempDirectory, code);

  const SavedRenderSettings savedSettings = saveRenderSettings();
  logStep("settings saved");

  GetSetProjectInfo(nullptr, "RENDER_SETTINGS", 64, true);
  GetSetProjectInfo(nullptr, "RENDER_BOUNDSFLAG", 4, true);
  GetSetProjectInfo(nullptr, "RENDER_CHANNELS", 2, true);
  GetSetProjectInfo(nullptr, "RENDER_SRATE", 48000, true);
  GetSetProjectInfo(nullptr, "RENDER_TAILFLAG", 0, true);
  GetSetProjectInfo(nullptr, "RENDER_TAILMS", 0, true);
  GetSetProjectInfo(nullptr, "RENDER_ADDTOPROJ", 0, true);
  GetSetProjectInfo(nullptr, "RENDER_DITHER", 16, true);
  GetSetProjectInfo(nullptr, "RENDER_NORMALIZE", 4 << 16, true);

  {
    const std::string directory = tempDirectory.string();
    std::vector<char> fileBuffer(directory.begin(), directory.end());
    fileBuffer.push_back('\0');
    GetSetProjectInfo_String(nullptr, "RENDER_FILE", fileBuffer.data(), true);

    const std::string pattern = "sprout_bake";
    std::vector<char> patternBuffer(pattern.begin(), pattern.end());
    patternBuffer.push_back('\0');
    GetSetProjectInfo_String(nullptr, "RENDER_PATTERN", patternBuffer.data(), true);
  }

  char targets[4096] = {};
  std::string target;
  if (GetSetProjectInfo_String(nullptr, "RENDER_TARGETS", targets, false)) {
    target = targets;
    const std::size_t separator = target.find(';');
    if (separator != std::string::npos) target.resize(separator);
  }
  if (target.empty()) target = (tempDirectory / "sprout_bake.wav").string();
  logStep("target resolved");

  Main_OnCommand(42230, 0);
  logStep("render returned");

  if (!std::filesystem::exists(target, code)) {
    for (const auto& entry : std::filesystem::directory_iterator(tempDirectory, code)) {
      if (entry.is_regular_file()) {
        target = entry.path().string();
        break;
      }
    }
  }

  bool ok = false;
  if (!std::filesystem::exists(target, code)) {
    error = "REAPER did not write " + target;
  } else {
    const std::uint64_t frames = exporting::outputFrameCount(
        variation.length, variation.sourceLength, variation.startOffset,
        variation.loop, 48000);
    if (frames == 0) {
      error = "\"" + variation.name + "\" has no frames to render";
    } else {
      layout::LayoutVariation baked;
      baked.audio = target;
      baked.name = variation.name;
      baked.length = static_cast<double>(frames) / 48000.0;
      baked.loop = false;
      baked.startOffset = 0;
      baked.playrate = 1;
      logStep("staging rendered take");
      ok = renderVariation(baked, output, error, warning);
    }
  }

  logStep("restoring project state");
  restoreRenderSettings(savedSettings);
  restoreTrackStates(trackStates);

  if (SetMediaItemInfo_Value != nullptr) {
    SetMediaItemInfo_Value(item, "D_VOL", savedItemVolume);
  }
  if (take != nullptr && SetMediaItemTakeInfo_Value != nullptr) {
    SetMediaItemTakeInfo_Value(take, "D_VOL", savedTakeVolume);
    SetMediaItemTakeInfo_Value(take, "D_PAN", savedTakePan);
  }

  SetMediaItemSelected(item, false);
  for (MediaItem* selected : previousSelection) SetMediaItemSelected(selected, true);
  if (UpdateArrange != nullptr) UpdateArrange();

  std::filesystem::remove_all(tempDirectory, code);
  logStep("done");
  return ok;
}

void writeStagingReport(const std::filesystem::path& bankDirectory,
                        const layout::LayoutBank& bank,
                        const std::map<std::string, std::string>& variationAudio) {
  std::ofstream report(bankDirectory / "staging.txt", std::ios::trunc);
  if (!report) return;

  const auto writeVariation = [&report, &variationAudio](const std::string& eventSlug,
                                                         const std::string& layerSlug,
                                                         const std::string& variationSlug) {
    const std::string key = eventSlug + "__" + layerSlug + "__" + variationSlug;
    report << "    variation " << variationSlug;
    const auto entry = variationAudio.find(key);
    if (entry != variationAudio.end()) report << " -> " << entry->second;
    report << "\n";
  };

  report << "Sprout staging\n";
  report << "bank " << bank.slug << "\n";
  for (const auto& event : bank.events) {
    report << "event " << event.slug << "\n";
    for (const auto& layer : event.layers) {
      report << "  layer " << layer.slug << " (" << layer.mode << ")\n";
      for (const auto& variation : layer.variations) {
        writeVariation(event.slug, layer.slug, variation.slug);
      }
    }
    for (const auto& group : event.groups) {
      report << "  group\n";
      for (const auto& layer : group.layers) {
        report << "  layer " << layer.slug << " (" << layer.mode << ")\n";
        for (const auto& variation : layer.variations) {
          writeVariation(event.slug, layer.slug, variation.slug);
        }
      }
    }
  }
}

}  // namespace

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

  const layout::LayoutBank& bank = projectLayout.banks[static_cast<std::size_t>(bankOrdinal)];
  const std::filesystem::path root = stagingRoot();
  const std::filesystem::path bankDirectory = root / bank.slug;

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

      const bool hasParentFx = layer.parentFxCount > 0;
      const bool hasLocalFx = layer.trackFxCount > 0 || variation.takeFxCount > 0;
      const bool hasFx = hasParentFx || hasLocalFx;
      std::ostringstream key;
      key << hash << ':' << (hasFx ? layer.id : std::string()) << ':'
          << (hasFx ? variation.id : std::string()) << ':'
          << std::setprecision(17) << variation.startOffset << ':'
          << variation.length << ':' << variation.playrate;
      const auto existing = staged.find(key.str());
      if (existing != staged.end()) {
        deduped += 1;
        variationAudio[variationKey] = existing->second;
        continue;
      }

      const std::filesystem::path output = bankDirectory / relative;
      std::string warning;
      bool stagedOk = false;
      if (hasParentFx) {
        stagedOk = stageRenderedVariation(variation, output, error, warning);
      } else if (hasLocalFx) {
        stagedOk = stageFxVariation(variation, output, error, warning);
      } else {
        stagedOk = renderVariation(variation, output, error, warning);
      }
      if (!stagedOk) return false;
      if (!warning.empty() && firstWarning.empty()) firstWarning = warning;

      staged[key.str()] = relative;
      variationAudio[variationKey] = relative;
      rendered += 1;
      if (hasFx) fxBaked += 1;

      const std::uint64_t size = std::filesystem::file_size(output, errorCode);
      if (!errorCode) bytes += size;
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

  writeStagingReport(bankDirectory, bank, variationAudio);

  std::string message = "Sprout: staged \"" + bank.name + "\" to " +
                        bankDirectory.string() + " (" + std::to_string(rendered) +
                        " file(s), " + std::to_string(deduped) + " deduped, " +
                        std::to_string(bytes) + " bytes).";
  if (fxBaked > 0) {
    message += " " + std::to_string(fxBaked) +
               " variation(s) baked through REAPER FX.";
  }
  if (!firstWarning.empty()) message += " " + firstWarning + ".";
  return {true, message};
}

}  // namespace sprout::exporter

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
#include <vector>

#include "authoring.h"
#include "export/manifest.h"
#include "export/plan.h"
#include "export/wav.h"
#include "model/model.h"
#include "version.h"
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

void clearTakeFx(MediaItem_Take* take) {
  if (take == nullptr || TakeFX_GetCount == nullptr || TakeFX_Delete == nullptr) return;
  while (TakeFX_GetCount(take) > 0) {
    if (!TakeFX_Delete(take, 0)) break;
  }
}

void logFolderFx(const char* text) {
  if (ShowConsoleMsg == nullptr) return;
  const std::string message = std::string("Sprout: folder-FX: ") + text + "\n";
  ShowConsoleMsg(message.c_str());
}

/**
 * Bake folder FX without the modal render action: apply the item's own track and
 * take FX, then move it temporarily onto each folder ancestor and apply that
 * track's FX in turn. The item is returned by the undo block.
 */
bool stageAncestorFxVariation(const layout::LayoutVariation& variation,
                              const std::filesystem::path& output, std::string& error,
                              std::string& warning) {
  if (variation.item == nullptr || Main_OnCommand == nullptr ||
      Undo_BeginBlock2 == nullptr || Undo_EndBlock2 == nullptr ||
      Undo_DoUndo2 == nullptr || GetMediaItem_Track == nullptr ||
      GetParentTrack == nullptr || MoveMediaItemToTrack == nullptr ||
      CountSelectedMediaItems == nullptr || GetSelectedMediaItem == nullptr ||
      SetMediaItemSelected == nullptr) {
    error = "this REAPER build is missing the folder-FX APIs";
    return false;
  }

  MediaItem* item = static_cast<MediaItem*>(variation.item);
  MediaTrack* originalTrack = GetMediaItem_Track(item);
  if (originalTrack == nullptr) {
    error = "\"" + variation.name + "\" has no track";
    return false;
  }
  logFolderFx("start");

  std::vector<MediaTrack*> ancestors;
  int guard = 0;
  for (MediaTrack* current = GetParentTrack(originalTrack);
       current != nullptr && guard < 64; current = GetParentTrack(current), guard += 1) {
    if (TrackFX_GetCount != nullptr && TrackFX_GetCount(current) == 0) continue;
    ancestors.push_back(current);
  }

  std::vector<MediaItem*> previousSelection;
  const int selectedCount = CountSelectedMediaItems(nullptr);
  for (int index = 0; index < selectedCount; index += 1) {
    MediaItem* selected = GetSelectedMediaItem(nullptr, index);
    if (selected != nullptr) previousSelection.push_back(selected);
  }
  for (MediaItem* selected : previousSelection) SetMediaItemSelected(selected, false);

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

  const std::string originalAudio = variation.audio;
  Undo_BeginBlock2(nullptr);

  const auto applyOnce = [&]() {
    if (SetMediaItemInfo_Value != nullptr) {
      SetMediaItemInfo_Value(item, "D_VOL", 1.0);
    }
    MediaItem_Take* current = GetActiveTake != nullptr ? GetActiveTake(item) : nullptr;
    if (current != nullptr && SetMediaItemTakeInfo_Value != nullptr) {
      SetMediaItemTakeInfo_Value(current, "D_VOL", 1.0);
      SetMediaItemTakeInfo_Value(current, "D_PAN", 0.0);
    }
    SetMediaItemSelected(item, true);
    Main_OnCommand(40209, 0);
    clearTakeFx(GetActiveTake != nullptr ? GetActiveTake(item) : nullptr);
  };

  applyOnce();
  logFolderFx("local FX applied");
  for (MediaTrack* ancestor : ancestors) {
    MoveMediaItemToTrack(item, ancestor);
    applyOnce();
    logFolderFx("ancestor FX applied");
  }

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
      logFolderFx("staging");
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

  // Return the item to its layer track even if a nested undo only reverts the
  // last apply-FX step.
  MoveMediaItemToTrack(item, originalTrack);

  Undo_EndBlock2(nullptr, "Sprout: bake folder FX", -1);
  const int undone = Undo_DoUndo2(nullptr);
  if (undone == 0 && ok) {
    ok = false;
    error = "baked \"" + variation.name +
            "\" but could not undo the temporary folder-FX apply; use REAPER undo";
  }
  if (UpdateArrange != nullptr) UpdateArrange();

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
  logFolderFx("restored");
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
      if (hasParentFx) {
        stagedOk = stageAncestorFxVariation(variation, output, error, warning);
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
      if (hasFx) {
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

  writeStagingReport(bankDirectory, bank, variationAudio);

  if (!exporting::writeBankManifest(bank, bankDirectory, variationAudio, error)) {
    return {false, "Sprout: " + error};
  }

  const std::uint64_t manifestSize =
      std::filesystem::file_size(bankDirectory / "bank.json", errorCode);
  if (!errorCode) stats.bytes += manifestSize;
  stats.warning = firstWarning;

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

bool validateStagedBank(const std::filesystem::path& stagingRoot,
                        const std::string& slug, std::string& error) {
  const std::filesystem::path bankJson = stagingRoot / slug / "bank.json";
  std::error_code code;
  if (!std::filesystem::is_regular_file(bankJson, code)) {
    error = "bank \"" + slug + "\" has no bank.json";
    return false;
  }

  sprout::model::Bank bank;
  std::string parseError;
  if (!sprout::model::loadBankFile(bankJson.string(), bank, parseError)) {
    error = "bank " + bankJson.string() + " is invalid: " + parseError;
    return false;
  }
  if (bank.events.empty()) {
    error = "bank \"" + slug + "\" has no events";
    return false;
  }

  int wavCount = 0;
  const std::filesystem::path audio = stagingRoot / slug / "audio";
  for (const auto& entry : std::filesystem::directory_iterator(audio, code)) {
    if (code) break;
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != ".wav") continue;
    sprout::exporting::WavInfo info;
    if (!sprout::exporting::verifyWav(entry.path().string(), -1, 48000, info, error)) {
      return false;
    }
    wavCount += 1;
  }
  if (code) {
    error = "could not read staged audio for \"" + slug + "\": " + code.message();
    return false;
  }
  if (wavCount == 0) {
    error = "bank \"" + slug + "\" staged no WAV audio";
    return false;
  }
  return true;
}

ExportResult exportBanksInteractive() {
  if (GetUserInputs == nullptr || GetUserFileName == nullptr ||
      ShowMessageBox == nullptr) {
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

  char destinationBuffer[4096] = {};
  if (!GetUserFileName(3, "Sprout: choose export destination",
                       std::filesystem::current_path().string().c_str(), "",
                       destinationBuffer, static_cast<int>(sizeof(destinationBuffer)))) {
    return {true, "Sprout: export cancelled; nothing written."};
  }
  const std::filesystem::path destinationRoot(destinationBuffer);
  const std::filesystem::path staging = stagingRoot();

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

  // Stage everything before touching the destination.
  std::vector<exporting::BankReport> reports;
  reports.reserve(selected.size());
  for (std::size_t index = 0; index < selected.size(); index += 1) {
    const StagingResult staged = stageBank(projectLayout, ordinals[index], staging);
    if (!staged.ok) {
      return {false, staged.message + " Nothing was published."};
    }
    reports.push_back(staged.stats);
  }

  // Native export gate: parse each manifest and re-check every staged WAV.
  for (const auto& slug : selected) {
    std::string validationError;
    if (!validateStagedBank(staging, slug, validationError)) {
      return {false, "Sprout: export blocked: " + validationError +
                         ". Nothing was published."};
    }
  }

  std::string publishError;
  if (!exporting::publishStagedSet(staging, destinationRoot, selected, publishError)) {
    return {false, "Sprout: " + publishError};
  }

  std::string reportPath;
  std::string reportError;
  std::string message =
      "Sprout: exported " + std::to_string(selected.size()) + " bank(s) to " +
      destinationRoot.string() + " as WAV audio. Manifest and WAV validation passed.";
  if (exporting::writeExportReport(destinationRoot, reports, projectLayout.warnings,
                                   SPROUT_VERSION, reportPath, reportError)) {
    message += " Report: " + reportPath + ".";
  } else {
    message += " The export report could not be written: " + reportError + ".";
  }
  return {true, message};
}

}  // namespace sprout::exporter

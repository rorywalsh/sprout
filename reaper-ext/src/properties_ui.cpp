#include "properties_ui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <commctrl.h>
#endif

#include "export_reaper.h"
#include "layout/layout.h"
#include "menu_picker.h"
#include "metadata/metadata.h"
#include "providers/provider_catalog.h"
#include "reaper_api.h"
#include "runtime_parameters.h"

namespace sprout::properties_ui {
namespace {

std::string trackString(MediaTrack* track, const char* key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  char buffer[65536] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

void setTrackString(MediaTrack* track, const char* key, const std::string& value) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaTrackInfo_String(track, fullKey.c_str(),
                              const_cast<char*>(value.c_str()), true);
}

std::string itemString(MediaItem* item, const char* key) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return {};
  char buffer[1024] = {};
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaItemInfo_String(item, fullKey.c_str(), buffer, false)) return {};
  return std::string(buffer);
}

void setItemString(MediaItem* item, const char* key, const std::string& value) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaItemInfo_String(item, fullKey.c_str(),
                             const_cast<char*>(value.c_str()), true);
}

std::string takeName(MediaItem* item) {
  if (item == nullptr || GetActiveTake == nullptr ||
      GetSetMediaItemTakeInfo_String == nullptr) {
    return {};
  }
  MediaItem_Take* take = GetActiveTake(item);
  if (take == nullptr) return {};
  char buffer[512] = {};
  if (!GetSetMediaItemTakeInfo_String(take, "P_NAME", buffer, false)) return {};
  return std::string(buffer);
}

double parseNumber(const std::string& text, double fallback) {
  if (text.empty()) return fallback;
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  return end == text.c_str() ? fallback : value;
}

std::string formatNumber(double value) {
  std::ostringstream out;
  out.precision(9);
  out << value;
  return out.str();
}

std::string runtimeProfileLabel(
    const sprout::exporter::ValidationTarget& target) {
  if (!target.configured) return "Runtime profile: none";
  if (!target.loaded) {
    return "Runtime profile: " + target.path + " [unreadable]";
  }
  return "Runtime profile: " +
         (target.capabilities.name.empty() ? target.path
                                           : target.capabilities.name);
}



bool isYes(const std::string& value) {
  return value == "yes" || value == "true" || value == "1";
}

std::string sanitizeCaption(std::string value) {
  for (char& character : value) {
    if (character == ',' || character == '\n' || character == '\r') character = ' ';
  }
  return value;
}

std::string itemName(MediaItem* item) {
  if (item == nullptr || GetSetMediaItemInfo_String == nullptr) return {};
  char buffer[1024] = {};
  if (!GetSetMediaItemInfo_String(item, "P_NAME", buffer, false)) return {};
  return std::string(buffer);
}

std::string sourceBaseName(MediaItem* item) {
  if (item == nullptr || GetActiveTake == nullptr ||
      GetMediaItemTake_Source == nullptr || GetMediaSourceFileName == nullptr) {
    return {};
  }
  MediaItem_Take* take = GetActiveTake(item);
  if (take == nullptr) return {};
  PCM_source* source = GetMediaItemTake_Source(take);
  if (source == nullptr) return {};
  char buffer[2048] = {};
  GetMediaSourceFileName(source, buffer, static_cast<int>(sizeof(buffer)));
  std::string path(buffer);
  const std::size_t slash = path.find_last_of("\\/");
  if (slash != std::string::npos) path = path.substr(slash + 1);
  const std::size_t dot = path.find_last_of('.');
  if (dot != std::string::npos && dot > 0) path = path.substr(0, dot);
  return path;
}

std::vector<std::string> splitCsv(const std::string& value) {
  std::vector<std::string> fields;
  std::string current;
  for (const char character : value) {
    if (character == ',') {
      fields.push_back(current);
      current.clear();
    } else {
      current.push_back(character);
    }
  }
  fields.push_back(current);
  return fields;
}

struct ItemRef {
  MediaItem* item = nullptr;
  int lane = 0;
  std::string name;
  std::string file;
  std::string display;
};

std::vector<ItemRef> playlistItems(MediaTrack* track) {
  std::vector<ItemRef> items;
  const int itemCount = CountTrackMediaItems(track);
  for (int index = 0; index < itemCount; index += 1) {
    MediaItem* item = GetTrackMediaItem(track, index);
    if (item == nullptr) continue;
    ItemRef ref;
    ref.item = item;
    ref.lane = static_cast<int>(GetMediaItemInfo_Value(item, "I_FIXEDLANE"));
    ref.file = sanitizeCaption(sourceBaseName(item));

    ref.name = sanitizeCaption(takeName(item));
    if (ref.name.empty()) ref.name = sanitizeCaption(itemName(item));
    if (ref.name.empty()) {
      ref.name = sanitizeCaption(
          itemString(item, metadata::kVariationSlugKey));
    }
    if (ref.name.empty()) ref.name = ref.file;
    if (ref.name.empty()) ref.name = "variation";

    ref.display = "L" + std::to_string(ref.lane + 1) + " " + ref.name;
    if (!ref.file.empty() && ref.file != ref.name) {
      ref.display += " - " + ref.file;
    }
    items.push_back(ref);
  }
  std::sort(items.begin(), items.end(),
            [](const ItemRef& left, const ItemRef& right) {
              return left.lane < right.lane;
            });
  return items;
}

#ifndef _WIN32

Result editPlaylistText(MediaTrack* track) {
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  std::vector<ItemRef> items = playlistItems(track);
  constexpr std::size_t kMaxEditedVariations = 12;
  const bool truncated = items.size() > kMaxEditedVariations;
  if (truncated) items.resize(kMaxEditedVariations);

  std::string mode = trackString(track, metadata::kPlaylistModeKey);
  if (mode.empty()) mode = "random";
  const std::string cooldown = trackString(track, metadata::kPlaylistCooldownKey);
  const std::string avoid = trackString(track, metadata::kPlaylistAvoidRepeatKey);

  std::ostringstream captions;
  captions << "Mode (random/shuffle/round_robin/concurrent),Cooldown seconds,"
              "Avoid repeat (yes/no)";
  std::ostringstream values;
  values << mode << ',' << (cooldown.empty() ? "0" : cooldown) << ','
         << (avoid.empty() || avoid != "0" ? "yes" : "no");

  for (const auto& ref : items) {
    const std::string captionName =
        ref.name.size() > 32 ? ref.name.substr(0, 32) : ref.name;
    captions << ",Weight: " << captionName << ",Cooldown: " << captionName;
    const std::string weight = itemString(ref.item, metadata::kVariationWeightKey);
    const std::string itemCooldown =
        itemString(ref.item, metadata::kVariationCooldownKey);
    values << ',' << (weight.empty() ? "1" : weight) << ',' << itemCooldown;
  }

  const std::string valueText = values.str();
  std::vector<char> buffer(valueText.begin(), valueText.end());
  buffer.push_back('\0');
  if (!GetUserInputs("Sprout: Variation pool",
                     static_cast<int>(3 + items.size() * 2), captions.str().c_str(),
                     buffer.data(), static_cast<int>(buffer.size()))) {
    return {true, "Sprout: variation pool unchanged."};
  }

  const std::vector<std::string> fields = splitCsv(buffer.data());
  if (fields.size() < 3 + items.size() * 2) {
    return {false, "Sprout: the variation pool dialog returned an unexpected value."};
  }

  const std::string newMode = fields[0];
  if (newMode != "random" && newMode != "shuffle" &&
      newMode != "round_robin" && newMode != "concurrent") {
    return {false, "Sprout: variation pool mode must be random, shuffle, round_robin or concurrent."};
  }
  const double newCooldown = parseNumber(fields[1], 0);
  if (newCooldown < 0) {
    return {false, "Sprout: variation pool cooldown must be zero or positive."};
  }

  for (std::size_t index = 0; index < items.size(); index += 1) {
    const std::string weightText = fields[3 + index * 2];
    const std::string cooldownText = fields[4 + index * 2];
    if (parseNumber(weightText, 1) <= 0) {
      return {false, "Sprout: variation pool weights must be greater than zero."};
    }
    if (!cooldownText.empty() && parseNumber(cooldownText, 0) < 0) {
      return {false, "Sprout: variation cooldowns must be zero or positive."};
    }
  }

  setTrackString(track, metadata::kPlaylistModeKey, newMode);
  setTrackString(track, metadata::kPlaylistCooldownKey, formatNumber(newCooldown));
  setTrackString(track, metadata::kPlaylistAvoidRepeatKey,
                 isYes(fields[2]) ? "1" : "0");

  for (std::size_t index = 0; index < items.size(); index += 1) {
    setItemString(items[index].item, metadata::kVariationWeightKey,
                  formatNumber(parseNumber(fields[3 + index * 2], 1)));
    setItemString(items[index].item, metadata::kVariationCooldownKey,
                  fields[4 + index * 2]);
  }

  std::string message = "Sprout: variation pool updated (" +
                        std::to_string(items.size()) + " variation(s))";
  if (truncated) message += "; only the first 12 lanes were edited";
  return {true, message + "."};
}

Result editScatterText(MediaTrack* track) {
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  const char* keys[] = {
      metadata::kScatterRateKey,       metadata::kScatterRateRandomKey,
      metadata::kScatterMaxCountKey,   metadata::kScatterMaxConcurrentKey,
      metadata::kScatterPanSpreadKey,  metadata::kScatterGainRandomKey,
      metadata::kScatterPitchRandomKey, metadata::kScatterCooldownKey,
      metadata::kScatterAvoidRepeatKey,
  };
  const char* captions[] = {
      "Spawn rate per second", "Rate random (0..1)", "Max count (0 = unlimited)",
      "Max concurrent",        "Pan spread (0..1)",  "Gain random dB",
      "Pitch random semitones", "Cooldown seconds",  "Avoid repeat (yes/no)",
  };
  const char* defaults[] = {"4", "0.25", "0", "8", "0.5", "0", "0", "0", "yes"};

  std::ostringstream captionText;
  std::ostringstream valueText;
  for (std::size_t index = 0; index < 9; index += 1) {
    if (index > 0) {
      captionText << ',';
      valueText << ',';
    }
    captionText << captions[index];
    std::string value = trackString(track, keys[index]);
    if (index == 8) value = (value.empty() || isYes(value)) ? "yes" : "no";
    valueText << (value.empty() ? defaults[index] : value);
  }

  char buffer[2048] = {};
  std::snprintf(buffer, sizeof(buffer), "%s", valueText.str().c_str());
  if (!GetUserInputs("Sprout: Scatter properties", 9, captionText.str().c_str(),
                     buffer, static_cast<int>(sizeof(buffer)))) {
    return {true, "Sprout: scatter properties unchanged."};
  }

  const std::vector<std::string> fields = splitCsv(buffer);
  if (fields.size() < 9) {
    return {false, "Sprout: the scatter dialog returned an unexpected value."};
  }

  const double rate = parseNumber(fields[0], 4);
  const double rateRandom = parseNumber(fields[1], 0.25);
  const double maxCount = parseNumber(fields[2], 0);
  const double maxConcurrent = parseNumber(fields[3], 8);
  const double panSpread = parseNumber(fields[4], 0.5);
  const double gainRandom = parseNumber(fields[5], 0);
  const double pitchRandom = parseNumber(fields[6], 0);
  const double cooldown = parseNumber(fields[7], 0);

  if (rate < 0 || rateRandom < 0 || rateRandom > 1 || maxCount < 0 ||
      maxConcurrent < 0 || panSpread < 0 || panSpread > 1 || gainRandom < 0 ||
      pitchRandom < 0 || cooldown < 0) {
    return {false, "Sprout: scatter values are outside their allowed ranges."};
  }

  const std::string values[] = {
      formatNumber(rate),      formatNumber(rateRandom), formatNumber(maxCount),
      formatNumber(maxConcurrent), formatNumber(panSpread), formatNumber(gainRandom),
      formatNumber(pitchRandom), formatNumber(cooldown),
      isYes(fields[8]) ? "1" : "0",
  };
  for (std::size_t index = 0; index < 9; index += 1) {
    setTrackString(track, keys[index], values[index]);
  }

  return {true, "Sprout: scatter properties updated."};
}

#else  // _WIN32

constexpr int kRange = 10000;
constexpr int kIdApply = 1001;
constexpr int kIdRevert = 1002;
constexpr int kIdClose = 1003;
constexpr int kIdCheckbox = 1004;
constexpr int kIdMode = 1005;
constexpr int kIdVariation = 1006;
constexpr int kIdInherit = 1007;
constexpr int kIdReadoutBase = 3000;

struct SliderSpec {
  std::string label;
  double min = 0;
  double max = 1;
  double step = 0;
  int decimals = 2;
  std::string suffix;
  double value = 0;
  bool unlimitedZero = false;
};

struct VariationState {
  MediaItem* item = nullptr;
  std::string label;
  double weight = 1;
  bool useLayerCooldown = true;
  double cooldownSec = 0;
};

enum class RowType {
  Slider,
  ModeCombo,
  Checkbox,
  VariationCombo,
  InheritCheckbox,
  Heading,
};

struct RowSpec {
  RowType type = RowType::Slider;
  int slider = -1;
  std::string text;
};

struct Dialog {
  std::string title;
  std::vector<RowSpec> rows;
  std::vector<SliderSpec> sliders;
  std::vector<VariationState> variations;
  std::vector<std::string> modes;
  std::string mode = "random";
  bool checkboxValue = true;
  bool showVariations = false;
  int selectedVariation = 0;
  bool done = false;
  bool applied = false;
  std::string message;
  std::function<bool(std::string&)> onApply;

  HWND window = nullptr;
  HWND modeCombo = nullptr;
  HWND checkbox = nullptr;
  HWND variationCombo = nullptr;
  HWND inheritCheckbox = nullptr;
  std::vector<HWND> sliderTracks;
  std::vector<HWND> sliderReadouts;

  std::vector<SliderSpec> initialSliders;
  std::vector<VariationState> initialVariations;
  std::string initialMode;
  bool initialCheckbox = true;
  int initialSelectedVariation = 0;
};

std::wstring wide(const std::string& text) {
  if (text.empty()) return {};
  const int length =
      MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
  if (length <= 0) return {};
  std::vector<wchar_t> buffer(static_cast<std::size_t>(length));
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, buffer.data(), length);
  return std::wstring(buffer.data());
}

std::string narrow(const std::wstring& text) {
  if (text.empty()) return {};
  const int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr,
                                         0, nullptr, nullptr);
  if (length <= 0) return {};
  std::vector<char> buffer(static_cast<std::size_t>(length));
  WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, buffer.data(), length,
                      nullptr, nullptr);
  return std::string(buffer.data());
}

int positionFromValue(const SliderSpec& slider) {
  if (slider.max <= slider.min) return 0;
  double ratio = (slider.value - slider.min) / (slider.max - slider.min);
  ratio = std::clamp(ratio, 0.0, 1.0);
  return static_cast<int>(std::lround(ratio * kRange));
}

double valueFromPosition(const SliderSpec& slider, int position) {
  const double ratio = static_cast<double>(position) / kRange;
  double value = slider.min + (slider.max - slider.min) * ratio;
  if (slider.step > 0) value = std::round(value / slider.step) * slider.step;
  return std::clamp(value, slider.min, slider.max);
}

std::string sliderText(const SliderSpec& slider) {
  if (slider.unlimitedZero && slider.value <= 0) return "unlimited";
  std::ostringstream out;
  out << std::fixed << std::setprecision(slider.decimals) << slider.value
      << slider.suffix;
  return out.str();
}

void loadVariationIntoRows(Dialog& dialog);

void updateCooldownEnabled(Dialog& dialog) {
  if (!dialog.showVariations || dialog.sliders.size() < 3 ||
      dialog.inheritCheckbox == nullptr || dialog.sliderTracks.size() < 3 ||
      dialog.sliderReadouts.size() < 3) {
    return;
  }
  const bool inherit =
      SendMessageW(dialog.inheritCheckbox, BM_GETCHECK, 0, 0) == BST_CHECKED;
  EnableWindow(dialog.sliderTracks[2], inherit ? FALSE : TRUE);
  EnableWindow(dialog.sliderReadouts[2], inherit ? FALSE : TRUE);
  SetWindowTextW(dialog.sliderReadouts[2],
                 inherit ? L"inherit" : wide(sliderText(dialog.sliders[2])).c_str());
}

void saveVariationFromRows(Dialog& dialog) {
  if (!dialog.showVariations || dialog.variations.empty() ||
      dialog.sliders.size() < 3) {
    return;
  }
  VariationState& variation =
      dialog.variations[static_cast<std::size_t>(dialog.selectedVariation)];
  variation.weight = dialog.sliders[1].value;
  variation.cooldownSec = dialog.sliders[2].value;
  variation.useLayerCooldown =
      SendMessageW(dialog.inheritCheckbox, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void setSliderVisual(Dialog& dialog, std::size_t index) {
  if (index >= dialog.sliders.size() || index >= dialog.sliderTracks.size() ||
      index >= dialog.sliderReadouts.size()) {
    return;
  }
  SendMessageW(dialog.sliderTracks[index], TBM_SETPOS, TRUE,
               positionFromValue(dialog.sliders[index]));
  SetWindowTextW(dialog.sliderReadouts[index],
                 wide(sliderText(dialog.sliders[index])).c_str());
}

bool cooldownInherited(const Dialog& dialog) {
  return dialog.showVariations && dialog.inheritCheckbox != nullptr &&
         SendMessageW(dialog.inheritCheckbox, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void updateValueFromReadout(Dialog& dialog, std::size_t index) {
  if (index >= dialog.sliders.size() || index >= dialog.sliderTracks.size() ||
      index >= dialog.sliderReadouts.size()) {
    return;
  }
  if (index == 2 && cooldownInherited(dialog)) return;

  wchar_t buffer[128] = {};
  GetWindowTextW(dialog.sliderReadouts[index], buffer,
                 static_cast<int>(sizeof(buffer) / sizeof(buffer[0])));
  const std::string text = narrow(buffer);
  SliderSpec& slider = dialog.sliders[index];
  double value =
      text == "unlimited" ? 0.0 : parseNumber(text, slider.value);
  value = std::clamp(value, slider.min, slider.max);
  if (slider.step > 0) value = std::round(value / slider.step) * slider.step;
  slider.value = std::clamp(value, slider.min, slider.max);

  SendMessageW(dialog.sliderTracks[index], TBM_SETPOS, TRUE,
               positionFromValue(slider));
  SetWindowTextW(dialog.sliderReadouts[index],
                 wide(sliderText(slider)).c_str());

  if (dialog.showVariations && !dialog.variations.empty()) {
    VariationState& variation =
        dialog.variations[static_cast<std::size_t>(dialog.selectedVariation)];
    if (index == 1) variation.weight = slider.value;
    if (index == 2) variation.cooldownSec = slider.value;
  }
}

void readAllReadouts(Dialog& dialog) {
  for (std::size_t index = 0; index < dialog.sliders.size(); index += 1) {
    updateValueFromReadout(dialog, index);
  }
}

void updateModeCombo(Dialog& dialog) {
  if (dialog.modeCombo == nullptr) return;
  int selected = 0;
  for (std::size_t index = 0; index < dialog.modes.size(); index += 1) {
    if (dialog.modes[index] == dialog.mode) {
      selected = static_cast<int>(index);
      break;
    }
  }
  SendMessageW(dialog.modeCombo, CB_SETCURSEL, selected, 0);
  dialog.mode = dialog.modes[static_cast<std::size_t>(selected)];
}

void readModeCombo(Dialog& dialog) {
  if (dialog.modeCombo == nullptr || dialog.modes.empty()) return;
  const int selected =
      static_cast<int>(SendMessageW(dialog.modeCombo, CB_GETCURSEL, 0, 0));
  if (selected >= 0 && selected < static_cast<int>(dialog.modes.size())) {
    dialog.mode = dialog.modes[static_cast<std::size_t>(selected)];
  }
}

void loadVariationIntoRows(Dialog& dialog) {
  if (!dialog.showVariations || dialog.variations.empty() ||
      dialog.sliders.size() < 3) {
    return;
  }
  const VariationState& variation =
      dialog.variations[static_cast<std::size_t>(dialog.selectedVariation)];
  dialog.sliders[1].value = variation.weight;
  dialog.sliders[2].value = variation.cooldownSec;
  setSliderVisual(dialog, 1);
  setSliderVisual(dialog, 2);
  SendMessageW(dialog.inheritCheckbox, BM_SETCHECK,
               variation.useLayerCooldown ? BST_CHECKED : BST_UNCHECKED, 0);
  updateCooldownEnabled(dialog);
}

void applyDialog(Dialog& dialog) {
  readAllReadouts(dialog);
  if (dialog.showVariations) saveVariationFromRows(dialog);
  readModeCombo(dialog);
  if (dialog.checkbox != nullptr) {
    dialog.checkboxValue =
        SendMessageW(dialog.checkbox, BM_GETCHECK, 0, 0) == BST_CHECKED;
  }

  std::string message;
  if (dialog.onApply && dialog.onApply(message)) {
    dialog.applied = true;
    dialog.message = message;
    dialog.done = true;
  } else {
    MessageBoxW(dialog.window, wide(message).c_str(), L"Sprout",
                MB_OK | MB_ICONWARNING);
  }
}

void revertDialog(Dialog& dialog) {
  dialog.sliders = dialog.initialSliders;
  dialog.variations = dialog.initialVariations;
  dialog.mode = dialog.initialMode;
  dialog.checkboxValue = dialog.initialCheckbox;
  dialog.selectedVariation = dialog.initialSelectedVariation;

  for (std::size_t index = 0; index < dialog.sliders.size(); index += 1) {
    setSliderVisual(dialog, index);
  }
  updateModeCombo(dialog);
  if (dialog.checkbox != nullptr) {
    SendMessageW(dialog.checkbox, BM_SETCHECK,
                 dialog.checkboxValue ? BST_CHECKED : BST_UNCHECKED, 0);
  }
  if (dialog.showVariations && !dialog.variations.empty()) {
    SendMessageW(dialog.variationCombo, CB_SETCURSEL, dialog.selectedVariation, 0);
    loadVariationIntoRows(dialog);
  }
}

LRESULT CALLBACK dialogProc(HWND window, UINT message, WPARAM wParam,
                            LPARAM lParam) {
  Dialog* dialog =
      reinterpret_cast<Dialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));

  switch (message) {
    case WM_CREATE:
      SetWindowLongPtrW(
          window, GWLP_USERDATA,
          reinterpret_cast<LONG_PTR>(
              reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
      return 0;

    case WM_HSCROLL:
      if (dialog != nullptr) {
        HWND track = reinterpret_cast<HWND>(lParam);
        const int token = static_cast<int>(GetWindowLongPtrW(track, GWLP_USERDATA));
        const int index = token - 1;
        if (index >= 0 && index < static_cast<int>(dialog->sliders.size())) {
          const int position = static_cast<int>(SendMessageW(track, TBM_GETPOS, 0, 0));
          dialog->sliders[static_cast<std::size_t>(index)].value =
              valueFromPosition(dialog->sliders[static_cast<std::size_t>(index)],
                                position);
          if (index == 2 && dialog->showVariations &&
              !dialog->variations.empty()) {
            dialog->variations[static_cast<std::size_t>(dialog->selectedVariation)]
                .cooldownSec = dialog->sliders[2].value;
            updateCooldownEnabled(*dialog);
          } else {
            SetWindowTextW(
                dialog->sliderReadouts[static_cast<std::size_t>(index)],
                wide(sliderText(dialog->sliders[static_cast<std::size_t>(index)]))
                    .c_str());
            if (index == 1 && dialog->showVariations &&
                !dialog->variations.empty()) {
              dialog->variations[static_cast<std::size_t>(dialog->selectedVariation)]
                  .weight = dialog->sliders[1].value;
            }
          }
        }
      }
      return 0;

    case WM_COMMAND: {
      const int id = LOWORD(wParam);
      const int notification = HIWORD(wParam);
      if (dialog == nullptr) return 0;

      if (id >= kIdReadoutBase &&
          id < kIdReadoutBase + static_cast<int>(dialog->sliders.size())) {
        if (notification == EN_KILLFOCUS) {
          updateValueFromReadout(*dialog,
                                 static_cast<std::size_t>(id - kIdReadoutBase));
        }
        return 0;
      }

      if (id == kIdApply || id == IDOK) {
        applyDialog(*dialog);
        return 0;
      }
      if (id == kIdRevert) {
        revertDialog(*dialog);
        return 0;
      }
      if (id == kIdClose || id == IDCANCEL) {
        dialog->done = true;
        return 0;
      }
      if (id == kIdCheckbox) {
        dialog->checkboxValue =
            SendMessageW(dialog->checkbox, BM_GETCHECK, 0, 0) == BST_CHECKED;
        return 0;
      }
      if (id == kIdInherit) {
        if (dialog->showVariations && !dialog->variations.empty()) {
          dialog->variations[static_cast<std::size_t>(dialog->selectedVariation)]
              .useLayerCooldown =
              SendMessageW(dialog->inheritCheckbox, BM_GETCHECK, 0, 0) ==
              BST_CHECKED;
        }
        updateCooldownEnabled(*dialog);
        return 0;
      }
      if (id == kIdVariation && notification == CBN_SELCHANGE) {
        const int selected =
            static_cast<int>(SendMessageW(dialog->variationCombo, CB_GETCURSEL, 0, 0));
        if (selected >= 0 &&
            selected < static_cast<int>(dialog->variations.size()) &&
            selected != dialog->selectedVariation) {
          readAllReadouts(*dialog);
          saveVariationFromRows(*dialog);
          dialog->selectedVariation = selected;
          loadVariationIntoRows(*dialog);
        }
        return 0;
      }
      return 0;
    }

    case WM_KEYDOWN:
      if (dialog != nullptr && wParam == VK_ESCAPE) {
        dialog->done = true;
        return 0;
      }
      break;

    case WM_CLOSE:
      if (dialog != nullptr) dialog->done = true;
      return 0;

    case WM_DESTROY:
      if (dialog != nullptr) dialog->done = true;
      return 0;

    case WM_CTLCOLORSTATIC:
      SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
      return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));

    default:
      break;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}

const wchar_t* kWindowClass = L"SproutPropertiesWindow";

void ensureWindowClass() {
  static bool registered = false;
  if (registered) return;

  INITCOMMONCONTROLSEX controls{};
  controls.dwSize = sizeof(controls);
  controls.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
  InitCommonControlsEx(&controls);

  WNDCLASSEXW windowClass{};
  windowClass.cbSize = sizeof(windowClass);
  windowClass.style = CS_DBLCLKS;
  windowClass.lpfnWndProc = dialogProc;
  windowClass.hInstance = GetModuleHandleW(nullptr);
  windowClass.hCursor =
      LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
  windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  windowClass.lpszClassName = kWindowClass;
  RegisterClassExW(&windowClass);
  registered = true;
}

int rowHeightFor(RowType type, int dpi) {
  switch (type) {
    case RowType::Checkbox:
    case RowType::InheritCheckbox:
    case RowType::Heading:
      return MulDiv(24, dpi, 96);
    default:
      return MulDiv(30, dpi, 96);
  }
}

void addFont(HWND control, HFONT font) {
  if (control != nullptr) SendMessageW(control, WM_SETFONT,
                                       reinterpret_cast<WPARAM>(font), TRUE);
}

HWND createLabel(HWND parent, const std::wstring& text, int x, int y, int width,
                 int height, DWORD style, HFONT font) {
  HWND control = CreateWindowExW(
      0, L"STATIC", text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, width,
      height, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  addFont(control, font);
  return control;
}

HWND createButton(HWND parent, const std::wstring& text, int id, int x, int y,
                  int width, int height, bool defaultButton, HFONT font) {
  HWND control = CreateWindowExW(
      0, L"BUTTON", text.c_str(),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP |
          (defaultButton ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
      x, y, width, height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
      GetModuleHandleW(nullptr), nullptr);
  addFont(control, font);
  return control;
}

void createSliderControl(Dialog& dialog, HWND parent, std::size_t index, int x,
                         int y, int labelWidth, int trackWidth, int valueWidth,
                         int rowHeight, int dpi, HFONT font) {
  const int gap = MulDiv(8, dpi, 96);
  SliderSpec& slider = dialog.sliders[index];

  createLabel(parent, wide(slider.label), x, y, labelWidth, rowHeight,
              SS_RIGHT | SS_CENTERIMAGE, font);

  HWND track = CreateWindowExW(
      0, L"msctls_trackbar32", L"",
      WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS | WS_TABSTOP,
      x + labelWidth + gap, y, trackWidth, rowHeight, parent, nullptr,
      GetModuleHandleW(nullptr), nullptr);
  SendMessageW(track, TBM_SETRANGE, TRUE, MAKELONG(0, kRange));
  SetWindowLongPtrW(track, GWLP_USERDATA,
                    static_cast<LONG_PTR>(static_cast<int>(index) + 1));
  dialog.sliderTracks[index] = track;

  const int editInset = MulDiv(3, dpi, 96);
  HWND readout = CreateWindowExW(
      0, L"EDIT", wide(sliderText(slider)).c_str(),
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_RIGHT | ES_AUTOHSCROLL,
      x + labelWidth + gap + trackWidth + gap, y + editInset, valueWidth,
      rowHeight - editInset * 2, parent,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(
          kIdReadoutBase + static_cast<int>(index))),
      GetModuleHandleW(nullptr), nullptr);
  addFont(readout, font);
  dialog.sliderReadouts[index] = readout;

  SendMessageW(track, TBM_SETPOS, TRUE, positionFromValue(slider));
}

bool showDialog(Dialog& dialog) {
  ensureWindowClass();

  const int dpi = [] {
    HDC dc = GetDC(nullptr);
    const int value = dc != nullptr ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc != nullptr) ReleaseDC(nullptr, dc);
    return std::max(96, value);
  }();

  const int margin = MulDiv(16, dpi, 96);
  const int gap = MulDiv(8, dpi, 96);
  const int labelWidth = MulDiv(170, dpi, 96);
  const int trackWidth = MulDiv(300, dpi, 96);
  const int valueWidth = MulDiv(100, dpi, 96);
  const int buttonWidth = MulDiv(90, dpi, 96);
  const int buttonHeight = MulDiv(30, dpi, 96);
  const int clientWidth =
      margin * 2 + labelWidth + gap + trackWidth + gap + valueWidth;

  int clientHeight = margin;
  for (const RowSpec& row : dialog.rows) {
    clientHeight += rowHeightFor(row.type, dpi);
  }
  clientHeight += gap + buttonHeight + margin;

  dialog.sliderTracks.assign(dialog.sliders.size(), nullptr);
  dialog.sliderReadouts.assign(dialog.sliders.size(), nullptr);
  dialog.initialSliders = dialog.sliders;
  dialog.initialVariations = dialog.variations;
  dialog.initialMode = dialog.mode;
  dialog.initialCheckbox = dialog.checkboxValue;
  dialog.initialSelectedVariation = dialog.selectedVariation;

  RECT windowRect{0, 0, clientWidth, clientHeight};
  const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
  const DWORD extendedStyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
  AdjustWindowRectEx(&windowRect, style, FALSE, extendedStyle);

  HWND parent = GetMainHwnd != nullptr ? GetMainHwnd() : nullptr;
  int x = CW_USEDEFAULT;
  int y = CW_USEDEFAULT;
  if (parent != nullptr) {
    RECT parentRect{};
    if (GetWindowRect(parent, &parentRect)) {
      x = parentRect.left +
          ((parentRect.right - parentRect.left) -
           (windowRect.right - windowRect.left)) /
              2;
      y = parentRect.top +
          ((parentRect.bottom - parentRect.top) -
           (windowRect.bottom - windowRect.top)) /
              2;
    }
  }

  HWND window = CreateWindowExW(
      extendedStyle, kWindowClass, wide(dialog.title).c_str(), style, x, y,
      windowRect.right - windowRect.left, windowRect.bottom - windowRect.top,
      parent, nullptr, GetModuleHandleW(nullptr), &dialog);
  if (window == nullptr) {
    dialog.message = "Sprout: could not create the properties window.";
    return false;
  }
  dialog.window = window;

  HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  int yPos = margin;
  for (const RowSpec& row : dialog.rows) {
    const int rowHeight = rowHeightFor(row.type, dpi);
    switch (row.type) {
      case RowType::Slider:
        if (row.slider >= 0 &&
            row.slider < static_cast<int>(dialog.sliders.size())) {
          createSliderControl(dialog, window,
                              static_cast<std::size_t>(row.slider), margin,
                              yPos, labelWidth, trackWidth, valueWidth, rowHeight,
                              dpi, font);
        }
        break;

      case RowType::ModeCombo: {
        createLabel(window, wide(row.text), margin, yPos, labelWidth, rowHeight,
                    SS_RIGHT | SS_CENTERIMAGE, font);
        HWND combo = CreateWindowExW(
            0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            margin + labelWidth + gap, yPos, trackWidth + valueWidth + gap,
            MulDiv(200, dpi, 96), window, reinterpret_cast<HMENU>(
                                             static_cast<INT_PTR>(kIdMode)),
            GetModuleHandleW(nullptr), nullptr);
        addFont(combo, font);
        for (const std::string& mode : dialog.modes) {
          SendMessageW(combo, CB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(wide(mode).c_str()));
        }
        dialog.modeCombo = combo;
        updateModeCombo(dialog);
        break;
      }

      case RowType::Checkbox:
      case RowType::InheritCheckbox: {
        const int id = row.type == RowType::Checkbox ? kIdCheckbox : kIdInherit;
        HWND check = CreateWindowExW(
            0, L"BUTTON", wide(row.text).c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, margin, yPos,
            trackWidth + labelWidth, rowHeight, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        addFont(check, font);
        if (row.type == RowType::Checkbox) {
          dialog.checkbox = check;
          SendMessageW(check, BM_SETCHECK,
                       dialog.checkboxValue ? BST_CHECKED : BST_UNCHECKED, 0);
        } else {
          dialog.inheritCheckbox = check;
        }
        break;
      }

      case RowType::VariationCombo: {
        createLabel(window, wide(row.text), margin, yPos, labelWidth, rowHeight,
                    SS_RIGHT | SS_CENTERIMAGE, font);
        HWND combo = CreateWindowExW(
            0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL |
                WS_HSCROLL,
            margin + labelWidth + gap, yPos, trackWidth + valueWidth + gap,
            MulDiv(240, dpi, 96), window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdVariation)),
            GetModuleHandleW(nullptr), nullptr);
        addFont(combo, font);
        for (const VariationState& variation : dialog.variations) {
          SendMessageW(combo, CB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(wide(variation.label).c_str()));
        }
        SendMessageW(combo, CB_SETDROPPEDWIDTH, MulDiv(720, dpi, 96), 0);
        dialog.variationCombo = combo;
        if (!dialog.variations.empty()) {
          SendMessageW(combo, CB_SETCURSEL, dialog.selectedVariation, 0);
        }
        break;
      }

      case RowType::Heading:
        createLabel(window, wide(row.text), margin, yPos, clientWidth - margin * 2,
                    rowHeight, SS_LEFT | SS_CENTERIMAGE, font);
        break;
    }
    yPos += rowHeight;
  }

  const int buttonY = clientHeight - margin - buttonHeight;
  int buttonX = clientWidth - margin - buttonWidth;
  createButton(window, L"Close", kIdClose, buttonX, buttonY, buttonWidth,
               buttonHeight, false, font);
  buttonX -= buttonWidth + gap;
  createButton(window, L"Revert", kIdRevert, buttonX, buttonY, buttonWidth,
               buttonHeight, false, font);
  buttonX -= buttonWidth + gap;
  createButton(window, L"Apply", kIdApply, buttonX, buttonY, buttonWidth,
               buttonHeight, true, font);

  if (dialog.showVariations && !dialog.variations.empty()) {
    loadVariationIntoRows(dialog);
  }

  if (parent != nullptr) EnableWindow(parent, FALSE);
  ShowWindow(window, SW_SHOW);
  UpdateWindow(window);
  SetForegroundWindow(window);

  MSG message{};
  while (!dialog.done) {
    const BOOL result = GetMessageW(&message, nullptr, 0, 0);
    if (result <= 0) break;
    if (!IsDialogMessageW(window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }

  if (parent != nullptr) EnableWindow(parent, TRUE);
  if (IsWindow(window)) DestroyWindow(window);
  return dialog.applied;
}

Result editPlaylistDialog(MediaTrack* track) {
  std::vector<ItemRef> items = playlistItems(track);

  Dialog dialog;
  dialog.title = "Sprout: Variation pool";
  dialog.modes = {"random", "shuffle", "round_robin", "concurrent"};
  dialog.mode = trackString(track, metadata::kPlaylistModeKey);
  if (std::find(dialog.modes.begin(), dialog.modes.end(), dialog.mode) ==
      dialog.modes.end()) {
    dialog.mode = "random";
  }
  const std::string avoid =
      trackString(track, metadata::kPlaylistAvoidRepeatKey);
  dialog.checkboxValue = avoid != "0" && avoid != "false";
  dialog.showVariations = !items.empty();

  SliderSpec layerCooldown;
  layerCooldown.label = "Layer cooldown";
  layerCooldown.min = 0;
  layerCooldown.max = 60;
  layerCooldown.step = 0.01;
  layerCooldown.decimals = 2;
  layerCooldown.suffix = " s";
  layerCooldown.value = std::clamp(
      parseNumber(trackString(track, metadata::kPlaylistCooldownKey), 0), 0.0,
      60.0);
  dialog.sliders.push_back(layerCooldown);

  dialog.rows.push_back({RowType::ModeCombo, -1, "Mode"});
  dialog.rows.push_back({RowType::Slider, 0, {}});
  dialog.rows.push_back(
      {RowType::Checkbox, -1, "Avoid immediate repeat"});

  if (dialog.showVariations) {
    for (const ItemRef& ref : items) {
      VariationState variation;
      variation.item = ref.item;
      variation.label = ref.display;
      variation.weight = std::clamp(
          parseNumber(itemString(ref.item, metadata::kVariationWeightKey), 1),
          0.1, 16.0);
      const std::string cooldownText =
          itemString(ref.item, metadata::kVariationCooldownKey);
      variation.useLayerCooldown = cooldownText.empty();
      variation.cooldownSec =
          cooldownText.empty() ? 0 : std::clamp(parseNumber(cooldownText, 0), 0.0, 60.0);
      dialog.variations.push_back(variation);
    }

    SliderSpec weight;
    weight.label = "Variation weight";
    weight.min = 0.1;
    weight.max = 16;
    weight.step = 0.01;
    weight.decimals = 2;
    weight.value = dialog.variations.front().weight;
    dialog.sliders.push_back(weight);

    SliderSpec variationCooldown;
    variationCooldown.label = "Variation cooldown";
    variationCooldown.min = 0;
    variationCooldown.max = 60;
    variationCooldown.step = 0.01;
    variationCooldown.decimals = 2;
    variationCooldown.suffix = " s";
    variationCooldown.value = dialog.variations.front().cooldownSec;
    dialog.sliders.push_back(variationCooldown);

    dialog.rows.push_back({RowType::Heading, -1, "Variations"});
    dialog.rows.push_back({RowType::VariationCombo, -1, "Variation"});
    dialog.rows.push_back({RowType::Slider, 1, {}});
    dialog.rows.push_back({RowType::Slider, 2, {}});
    dialog.rows.push_back(
        {RowType::InheritCheckbox, -1, "Use layer cooldown"});
  }

  dialog.onApply = [&dialog, track](std::string& message) {
    if (dialog.showVariations) saveVariationFromRows(dialog);

    const std::string mode = dialog.mode;
    if (mode != "random" && mode != "shuffle" && mode != "round_robin" &&
        mode != "concurrent") {
      message =
          "Sprout: variation pool mode must be random, shuffle, round_robin or concurrent.";
      return false;
    }

    setTrackString(track, metadata::kPlaylistModeKey, mode);
    setTrackString(track, metadata::kPlaylistCooldownKey,
                   formatNumber(dialog.sliders[0].value));
    setTrackString(track, metadata::kPlaylistAvoidRepeatKey,
                   dialog.checkboxValue ? "1" : "0");

    for (const VariationState& variation : dialog.variations) {
      setItemString(variation.item, metadata::kVariationWeightKey,
                    formatNumber(variation.weight));
      if (variation.useLayerCooldown) {
        setItemString(variation.item, metadata::kVariationCooldownKey, "");
      } else {
        setItemString(variation.item, metadata::kVariationCooldownKey,
                      formatNumber(variation.cooldownSec));
      }
    }

    message = "Sprout: variation pool updated (" +
              std::to_string(dialog.variations.size()) + " variation(s)).";
    return true;
  };

  if (!showDialog(dialog)) {
    if (!dialog.message.empty()) return {false, dialog.message};
    return {true, "Sprout: variation pool unchanged."};
  }
  return {true, dialog.message};
}

Result editScatterDialog(MediaTrack* track) {
  struct ScatterSlider {
    const char* key;
    const char* label;
    double min;
    double max;
    double step;
    int decimals;
    const char* suffix;
    double fallback;
    bool unlimitedZero;
  };
  const ScatterSlider sliders[] = {
      {metadata::kScatterRateKey, "Spawn rate", 0, 100, 0.01, 2, " /s", 4, false},
      {metadata::kScatterRateRandomKey, "Rate random", 0, 1, 0.01, 2, "", 0.25,
       false},
      {metadata::kScatterMaxCountKey, "Max count", 0, 1000, 1, 0, "", 0, true},
      {metadata::kScatterMaxConcurrentKey, "Max concurrent", 0, 256, 1, 0, "", 8,
       false},
      {metadata::kScatterPanSpreadKey, "Pan spread", 0, 1, 0.01, 2, "", 0.5,
       false},
      {metadata::kScatterGainRandomKey, "Gain random", 0, 60, 0.1, 1, " dB", 0,
       false},
      {metadata::kScatterPitchRandomKey, "Pitch random", 0, 48, 0.01, 2, " st", 0,
       false},
      {metadata::kScatterCooldownKey, "Cooldown", 0, 60, 0.01, 2, " s", 0, false},
  };

  Dialog dialog;
  dialog.title = "Sprout: Scatter properties";

  for (std::size_t index = 0; index < 8; index += 1) {
    const ScatterSlider& spec = sliders[index];
    SliderSpec slider;
    slider.label = spec.label;
    slider.min = spec.min;
    slider.max = spec.max;
    slider.step = spec.step;
    slider.decimals = spec.decimals;
    slider.suffix = spec.suffix;
    slider.value = std::clamp(
        parseNumber(trackString(track, spec.key), spec.fallback), slider.min,
        slider.max);
    slider.unlimitedZero = spec.unlimitedZero;
    dialog.sliders.push_back(slider);
    dialog.rows.push_back(
        {RowType::Slider, static_cast<int>(index), {}});
  }

  const std::string avoid =
      trackString(track, metadata::kScatterAvoidRepeatKey);
  dialog.checkboxValue = avoid != "0" && avoid != "false";
  dialog.rows.push_back(
      {RowType::Checkbox, -1, "Avoid immediate repeat"});

  dialog.onApply = [&](std::string& message) {
    for (std::size_t index = 0; index < 8; index += 1) {
      setTrackString(track, sliders[index].key,
                     formatNumber(dialog.sliders[index].value));
    }
    setTrackString(track, metadata::kScatterAvoidRepeatKey,
                   dialog.checkboxValue ? "1" : "0");
    message = "Sprout: scatter properties updated.";
    return true;
  };

  if (!showDialog(dialog)) {
    if (!dialog.message.empty()) return {false, dialog.message};
    return {true, "Sprout: scatter properties unchanged."};
  }
  return {true, dialog.message};
}

#endif  // _WIN32

}  // namespace

namespace {

struct FxParamDef {
  const char* name;
  double defaultValue;
  double min;
  double max;
};

std::vector<FxParamDef> fxParamDefs(const std::string& type) {
  if (type == "gain") return {{"gainDb", 0, -24, 24}};
  if (type == "lowpass" || type == "highpass" || type == "bandpass") {
    return {{"cutoffHz", 1000, 20, 24000}, {"q", 0.707, 0.05, 20}};
  }
  if (type == "peaking" || type == "lowshelf" || type == "highshelf") {
    return {{"cutoffHz", 1000, 20, 24000},
            {"q", 0.707, 0.05, 20},
            {"gainDb", 0, -24, 24}};
  }
  if (type == "compressor") {
    return {{"thresholdDb", -20, -96, 0},
            {"ratio", 4, 1, 20},
            {"attackMs", 10, 0, 1000},
            {"releaseMs", 100, 0, 5000},
            {"kneeDb", 6, 0, 40}};
  }
  if (type == "delay") {
    return {{"timeMs", 250, 0, 5000},
            {"feedback", 0.3, 0, 0.99},
            {"mix", 0.3, 0, 1}};
  }
  return {};
}

std::string trimText(std::string value) {
  const std::size_t first = value.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  const std::size_t last = value.find_last_not_of(" \t");
  return value.substr(first, last - first + 1);
}

bool parseStrictNumber(const std::string& text, double& value) {
  const std::string trimmed = trimText(text);
  if (trimmed.empty()) return false;
  char* end = nullptr;
  value = std::strtod(trimmed.c_str(), &end);
  return end != trimmed.c_str() && *end == '\0' && std::isfinite(value);
}

bool promptFxParams(const metadata::FxSpec& current, const std::string& type,
                    metadata::FxSpec& updated, std::string& error) {
  error.clear();
  const std::vector<FxParamDef> defs = fxParamDefs(type);
  if (defs.empty()) {
    error = "Sprout: unknown FX type \"" + type + "\".";
    return false;
  }

  std::ostringstream captions;
  std::ostringstream values;
  for (std::size_t index = 0; index < defs.size(); index += 1) {
    if (index > 0) {
      captions << ',';
      values << ',';
    }
    captions << defs[index].name;
    const auto existing = current.params.find(defs[index].name);
    values << (existing == current.params.end() ? defs[index].defaultValue
                                                : existing->second);
  }
  captions << ",Bypass (yes/no)";
  values << ',' << (current.bypass ? "yes" : "no");

  char buffer[1024] = {};
  std::snprintf(buffer, sizeof(buffer), "%s", values.str().c_str());
  if (!GetUserInputs("Sprout: Standard FX", static_cast<int>(defs.size() + 1),
                     captions.str().c_str(), buffer,
                     static_cast<int>(sizeof(buffer)))) {
    return false;
  }

  const std::vector<std::string> fields = splitCsv(buffer);
  if (fields.size() < defs.size() + 1) {
    error = "Sprout: the FX dialog returned an unexpected value.";
    return false;
  }

  updated = current;
  updated.type = type;
  updated.params.clear();
  for (std::size_t index = 0; index < defs.size(); index += 1) {
    double value = 0;
    if (!parseStrictNumber(fields[index], value)) {
      error = std::string("Sprout: ") + defs[index].name + " must be a number.";
      return false;
    }
    if (value < defs[index].min || value > defs[index].max) {
      error = std::string("Sprout: ") + defs[index].name + " must be between " +
              formatNumber(defs[index].min) + " and " +
              formatNumber(defs[index].max) + ".";
      return false;
    }
    updated.params[defs[index].name] = value;
  }
  updated.bypass = isYes(trimText(fields[defs.size()]));
  return true;
}

bool promptFxType(const exporter::ValidationTarget& target, std::string& type) {
  const std::vector<std::string> types = {
      "gain",     "lowpass",   "highpass", "bandpass", "peaking",
      "lowshelf", "highshelf", "compressor", "delay"};

  std::vector<menu_picker::Entry> entries;
  menu_picker::Entry header;
  header.enabled = false;
  header.label = runtimeProfileLabel(target);
  entries.push_back(header);
  menu_picker::Entry separator;
  separator.separator = true;
  entries.push_back(separator);

  for (std::size_t index = 0; index < types.size(); index += 1) {
    menu_picker::Entry entry;
    entry.id = static_cast<int>(index + 1);
    entry.enabled = exporter::standardFxSupported(target, types[index]);
    entry.label = types[index] + (entry.enabled ? "" : " [not in target]");
    entries.push_back(entry);
  }

  const int action = menu_picker::choose("Sprout: Standard FX", entries);
  if (action < 1 || static_cast<std::size_t>(action) > types.size()) {
    return false;
  }
  type = types[static_cast<std::size_t>(action - 1)];
  return true;
}

}  // namespace

Result editBankFx(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select an event or group folder track."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  std::vector<metadata::FxSpec> fx;
  std::vector<metadata::Issue> issues;
  std::string original = trackString(track, metadata::kFxKey);
  if (!metadata::parseFxChain(original, fx, issues)) {
    const std::string repaired = metadata::repairMissingFxIds(original);
    std::vector<metadata::FxSpec> repairedFx;
    std::vector<metadata::Issue> repairedIssues;
    if (repaired != original &&
        metadata::parseFxChain(repaired, repairedFx, repairedIssues)) {
      fx = std::move(repairedFx);
    } else {
      const std::string detail =
          issues.empty() ? std::string{} : " " + issues.front().message;
      return {false, "Sprout: existing standard FX is invalid." + detail};
    }
  }

  const exporter::ValidationTarget target = exporter::currentValidationTarget();

  // Opening the editor on an empty chain goes straight to the FX type menu.
  if (fx.empty()) {
    std::string type;
    if (!promptFxType(target, type)) {
      return {true, "Sprout: standard FX unchanged."};
    }
    metadata::FxSpec added;
    added.type = type;
    std::string error;
    if (!promptFxParams({}, type, added, error)) {
      if (!error.empty()) ShowMessageBox(error.c_str(), "Sprout: Standard FX", 0);
      return {true, "Sprout: standard FX unchanged."};
    }
    added.id = layout::newUuidV7();
    fx.push_back(added);
  }

  enum Action {
    kAdd = 1,
    kEdit,
    kRemove,
    kUp,
    kDown,
    kClear,
    kDone,
  };

  const auto addFx = [&]() -> bool {
    std::string type;
    if (!promptFxType(target, type)) return false;
    if (!metadata::isKnownFxType(type)) {
      ShowMessageBox(("Sprout: unknown FX type \"" + type + "\".").c_str(),
                     "Sprout: Standard FX", 0);
      return false;
    }
    metadata::FxSpec added;
    added.type = type;
    std::string error;
    if (!promptFxParams({}, type, added, error)) {
      if (!error.empty()) ShowMessageBox(error.c_str(), "Sprout: Standard FX", 0);
      return false;
    }
    added.id = layout::newUuidV7();
    fx.push_back(added);
    return true;
  };

  const auto chooseProcessor = [&](const std::string& action,
                                   std::size_t& index) -> bool {
    std::vector<std::string> labels;
    for (std::size_t i = 0; i < fx.size(); i += 1) {
      std::string label = fx[i].type;
      if (!fx[i].id.empty()) {
        label += " (" + fx[i].id.substr(0, 8) + ")";
      }
      if (fx[i].bypass) label += " [bypass]";
      labels.push_back(label);
    }
    const int choice =
        menu_picker::choose("Sprout: Standard FX - " + action, labels);
    if (choice < 0) return false;
    index = static_cast<std::size_t>(choice);
    return true;
  };

  for (;;) {
    std::vector<menu_picker::Entry> entries;
    if (target.configured) {
      menu_picker::Entry targetHeader;
      targetHeader.enabled = false;
      targetHeader.label = runtimeProfileLabel(target);
      entries.push_back(targetHeader);
    }
    for (std::size_t i = 0; i < fx.size(); i += 1) {
      menu_picker::Entry header;
      header.enabled = false;
      header.label = std::to_string(i + 1) + ") " + fx[i].type;
      if (!fx[i].id.empty()) {
        header.label += " (" + fx[i].id.substr(0, 8) + ")";
      }
      if (fx[i].bypass) header.label += " [bypass]";
      if (!exporter::standardFxSupported(target, fx[i].type)) {
        header.label += " [not in target]";
      }
      if (!fx[i].params.empty()) {
        header.label +=
            " [" + std::to_string(fx[i].params.size()) + " param(s)]";
      }
      entries.push_back(header);
    }

    if (!entries.empty()) {
      menu_picker::Entry separator;
      separator.separator = true;
      entries.push_back(separator);
    }
    entries.push_back({"Add standard FX...", kAdd});
    if (!fx.empty()) {
      entries.push_back({"Edit processor...", kEdit});
      entries.push_back({"Remove processor...", kRemove});
      entries.push_back({"Move up", kUp});
      entries.push_back({"Move down", kDown});
      entries.push_back({"Clear chain", kClear});
    }
    entries.push_back({"Done", kDone});

    const int action = menu_picker::choose("Sprout: Standard FX", entries);
    if (action < 0 || action == kDone) break;
    if (action == kAdd) {
      addFx();
      continue;
    }
    if (fx.empty()) {
      ShowMessageBox("Sprout: there are no standard FX to edit.",
                     "Sprout: Standard FX", 0);
      continue;
    }
    if (action == kClear) {
      if (ShowMessageBox("Clear every standard FX processor on this folder?",
                         "Sprout: Standard FX", 4) == 6) {
        fx.clear();
      }
      continue;
    }

    std::size_t index = 0;
    if (!chooseProcessor("select a processor", index)) continue;

    if (action == kEdit) {
      metadata::FxSpec updated = fx[index];
      std::string error;
      if (!promptFxParams(fx[index], fx[index].type, updated, error)) {
        if (!error.empty()) ShowMessageBox(error.c_str(), "Sprout: Standard FX", 0);
        continue;
      }
      fx[index] = updated;
    } else if (action == kRemove) {
      fx.erase(fx.begin() + static_cast<std::ptrdiff_t>(index));
    } else if (action == kUp && index > 0) {
      std::swap(fx[index], fx[index - 1]);
    } else if (action == kDown && index + 1 < fx.size()) {
      std::swap(fx[index], fx[index + 1]);
    }
  }

  const std::string serialised = metadata::serialiseFxChain(fx);
  if (serialised == original) {
    return {true, "Sprout: standard FX unchanged."};
  }
  setTrackString(track, metadata::kFxKey, serialised);
  return {true, "Sprout: standard FX updated."};
}

std::string vendorFromProvider(const std::string& provider) {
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
  return metadata::isValidVendorSlug(vendor) ? vendor : std::string{};
}

std::string chooseProvider(const providers::Catalog& catalog,
                           const exporter::ValidationTarget& target) {
  std::vector<std::string> ids;
  std::vector<menu_picker::Entry> entries;

  if (target.configured) {
    menu_picker::Entry header;
    header.enabled = false;
    header.label = runtimeProfileLabel(target);
    entries.push_back(header);
    menu_picker::Entry separator;
    separator.separator = true;
    entries.push_back(separator);
  }

  for (const auto& entry : catalog.providers) {
    if (entry.second.kind != "effect") continue;
    ids.push_back(entry.first);
    menu_picker::Entry option;
    option.id = static_cast<int>(ids.size());
    option.enabled = exporter::providerSupported(target, entry.second);
    option.label = entry.first + " (" + entry.second.name + ")" +
                   (option.enabled ? "" : " [not in target]");
    entries.push_back(option);
  }

  if (ids.empty()) {
    ShowMessageBox(
        "Sprout: no effect providers are installed. Add a provider package to "
        "Sprout/providers or set SPROUT_PROVIDER_PATH, then reopen this dialog.",
        "Sprout: Provider FX", 0);
    return {};
  }

  const int action = menu_picker::choose("Sprout: Provider FX", entries);
  if (action < 1 || static_cast<std::size_t>(action) > ids.size()) return {};
  return ids[static_cast<std::size_t>(action - 1)];
}

bool promptExtFxParams(const metadata::ExtFxSpec& current,
                       const providers::Provider* provider,
                       metadata::ExtFxSpec& updated, std::string& error) {
  error.clear();
  std::ostringstream params;
  bool firstParam = true;
  for (const auto& param : current.params) {
    if (!firstParam) params << ';';
    firstParam = false;
    params << param.first << '=' << formatNumber(param.second);
  }

  char paramsBuffer[4096] = {};
  std::snprintf(paramsBuffer, sizeof(paramsBuffer), "%s", params.str().c_str());
  if (!GetUserInputs("Sprout: Provider FX", 1, "Params (name=value;...)",
                     paramsBuffer, static_cast<int>(sizeof(paramsBuffer)))) {
    return false;
  }

  char bypassBuffer[32] = {};
  std::snprintf(bypassBuffer, sizeof(bypassBuffer), "%s",
                current.bypass ? "yes" : "no");
  if (!GetUserInputs("Sprout: Provider FX", 1, "Bypass (yes/no)", bypassBuffer,
                     static_cast<int>(sizeof(bypassBuffer)))) {
    return false;
  }

  updated = current;
  updated.params.clear();
  const std::string text = trimText(paramsBuffer);
  if (!text.empty()) {
    std::string currentPair;
    std::vector<std::string> pairs;
    for (const char character : text) {
      if (character == ';') {
        pairs.push_back(currentPair);
        currentPair.clear();
      } else {
        currentPair.push_back(character);
      }
    }
    pairs.push_back(currentPair);

    for (const std::string& rawPair : pairs) {
      const std::string pair = trimText(rawPair);
      if (pair.empty()) continue;
      const std::size_t equals = pair.find('=');
      if (equals == std::string::npos || equals == 0) {
        error = "Sprout: provider FX params must be name=value;...";
        return false;
      }
      const std::string name = trimText(pair.substr(0, equals));
      double value = 0;
      if (!parseStrictNumber(pair.substr(equals + 1), value)) {
        error = "Sprout: provider FX parameter \"" + name +
                "\" must be a number.";
        return false;
      }
      if (value < 0 || value > 1) {
        error = "Sprout: provider FX parameter \"" + name +
                "\" must be normalized 0..1.";
        return false;
      }
      if (provider != nullptr) {
        bool declared = false;
        for (const auto& parameter : provider->parameters) {
          if (parameter.id == name) {
            declared = true;
            break;
          }
        }
        if (!declared) {
          error = "Sprout: provider \"" + provider->id +
                  "\" does not declare parameter \"" + name + "\".";
          return false;
        }
      }
      updated.params[name] = value;
    }
  }
  updated.bypass = isYes(trimText(bypassBuffer));
  return true;
}

Result editExtensionFx(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select an event or group folder track."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  std::vector<metadata::ExtFxSpec> fx;
  std::vector<metadata::Issue> issues;
  const std::string original = trackString(track, metadata::kExtFxKey);
  if (!metadata::parseExtFxChain(original, fx, issues)) {
    const std::string detail =
        issues.empty() ? std::string{} : " " + issues.front().message;
    return {false, "Sprout: existing provider FX is invalid." + detail};
  }

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const exporter::ValidationTarget target = exporter::currentValidationTarget();

  const auto addProviderFx = [&]() -> bool {
    const std::string provider = chooseProvider(catalog, target);
    if (provider.empty()) return false;

    std::string vendor = vendorFromProvider(provider);
    if (vendor.empty()) {
      char vendorBuffer[128] = {};
      if (!GetUserInputs("Sprout: Provider FX", 1,
                         "Vendor slug (lowercase a-z, 0-9, _)", vendorBuffer,
                         static_cast<int>(sizeof(vendorBuffer)))) {
        return false;
      }
      vendor = trimText(vendorBuffer);
      if (!metadata::isValidVendorSlug(vendor)) {
        ShowMessageBox("Sprout: vendor must be a lowercase slug.",
                       "Sprout: Provider FX", 0);
        return false;
      }
    }

    metadata::ExtFxSpec added;
    added.id = layout::newUuidV7();
    added.vendor = vendor;
    added.provider = provider;
    if (const providers::Provider* package = catalog.find(provider)) {
      for (const auto& parameter : package->parameters) {
        added.params[parameter.id] = parameter.defaultValue;
      }
    }
    fx.push_back(added);
    return true;
  };

  // Opening the editor on an empty chain goes straight to the provider list.
  if (fx.empty() && !addProviderFx()) {
    return {true, "Sprout: provider FX unchanged."};
  }

  enum Action {
    kAdd = 1,
    kEdit,
    kExpose,
    kRemove,
    kUp,
    kDown,
    kClear,
    kDone,
  };

  const auto chooseProcessor = [&](const std::string& action,
                                   std::size_t& index) -> bool {
    std::vector<std::string> labels;
    for (std::size_t i = 0; i < fx.size(); i += 1) {
      std::string label = fx[i].provider;
      if (!fx[i].id.empty()) {
        label += " (" + fx[i].id.substr(0, 8) + ")";
      }
      if (!fx[i].params.empty()) {
        label += " [" + std::to_string(fx[i].params.size()) + " param(s)]";
      }
      const providers::Provider* provider = catalog.find(fx[i].provider);
      if (provider != nullptr && !exporter::providerSupported(target, *provider)) {
        label += " [not in target]";
      }
      labels.push_back(label);
    }
    const int choice =
        menu_picker::choose("Sprout: Provider FX - " + action, labels);
    if (choice < 0) return false;
    index = static_cast<std::size_t>(choice);
    return true;
  };

  for (;;) {
    std::vector<menu_picker::Entry> entries;
    if (target.configured) {
      menu_picker::Entry targetHeader;
      targetHeader.enabled = false;
      targetHeader.label = runtimeProfileLabel(target);
      entries.push_back(targetHeader);
    }
    for (std::size_t i = 0; i < fx.size(); i += 1) {
      menu_picker::Entry header;
      header.enabled = false;
      header.label = std::to_string(i + 1) + ") " + fx[i].provider;
      if (!fx[i].id.empty()) {
        header.label += " (" + fx[i].id.substr(0, 8) + ")";
      }
      if (!fx[i].params.empty()) {
        header.label +=
            " [" + std::to_string(fx[i].params.size()) + " param(s)]";
      }
      const providers::Provider* provider = catalog.find(fx[i].provider);
      if (provider == nullptr) {
        header.label += " [missing provider]";
      } else if (!provider->platformBinary) {
        header.label += " [provider unavailable]";
      } else if (!exporter::providerSupported(target, *provider)) {
        header.label += " [not in target]";
      }
      entries.push_back(header);
    }

    if (!entries.empty()) {
      menu_picker::Entry separator;
      separator.separator = true;
      entries.push_back(separator);
    }
    entries.push_back({"Add provider...", kAdd});
    if (!fx.empty()) {
      entries.push_back({"Edit processor...", kEdit});
      entries.push_back({"Expose parameter...", kExpose});
      entries.push_back({"Remove processor...", kRemove});
      entries.push_back({"Move up", kUp});
      entries.push_back({"Move down", kDown});
      entries.push_back({"Clear chain", kClear});
    }
    entries.push_back({"Done", kDone});

    const int action = menu_picker::choose("Sprout: Provider FX", entries);
    if (action < 0 || action == kDone) break;
    if (action == kAdd) {
      addProviderFx();
      continue;
    }

    if (fx.empty()) {
      ShowMessageBox("Sprout: there are no provider FX to edit.",
                     "Sprout: Provider FX", 0);
      continue;
    }

    std::size_t index = 0;
    if (action == kClear) {
      if (ShowMessageBox("Clear every provider FX on this folder?",
                         "Sprout: Provider FX", 4) == 6) {
        fx.clear();
      }
      continue;
    }

    if (!chooseProcessor("select a processor", index)) continue;

    if (action == kEdit) {
      metadata::ExtFxSpec updated;
      std::string error;
      if (!promptExtFxParams(fx[index], catalog.find(fx[index].provider),
                             updated, error)) {
        if (!error.empty()) {
          ShowMessageBox(error.c_str(), "Sprout: Provider FX", 0);
        }
        continue;
      }
      fx[index] = updated;
    } else if (action == kRemove) {
      fx.erase(fx.begin() + static_cast<std::ptrdiff_t>(index));
    } else if (action == kUp && index > 0) {
      std::swap(fx[index], fx[index - 1]);
    } else if (action == kDown && index + 1 < fx.size()) {
      std::swap(fx[index], fx[index + 1]);
    } else if (action == kExpose) {
      if (fx[index].provider.empty()) {
        ShowMessageBox("Sprout: this processor has no provider.",
                       "Sprout: Provider FX", 0);
        continue;
      }
      std::string groupId = trackString(track, metadata::kGroupIdKey);
      if (groupId.empty()) groupId = "master";
      const runtime_parameters::Result result =
          runtime_parameters::exposeFx(track, fx[index].id, groupId,
                                       fx[index].provider);
      if (!result.ok) {
        ShowMessageBox(result.message.c_str(), "Sprout: Provider FX", 0);
      } else if (ShowConsoleMsg != nullptr) {
        const std::string message = "!SHOW:" + result.message + "\n";
        ShowConsoleMsg(message.c_str());
      }
    }
  }

  const std::string serialised = metadata::serialiseExtFxChain(fx);
  if (serialised == original) {
    return {true, "Sprout: provider FX unchanged."};
  }
  setTrackString(track, metadata::kExtFxKey, serialised);
  return {true, "Sprout: provider FX updated."};
}

Result editBank(MediaTrack* track) {
  if (track == nullptr) return {false, "Sprout: select a bank folder."};
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  std::string name = trackString(track, metadata::kBankNameKey);
  if (name.empty()) {
    char trackName[512] = {};
    if (GetTrackName != nullptr && GetTrackName(track, trackName,
                                               static_cast<int>(sizeof(trackName)))) {
      name = trackName;
    }
  }

  const std::string reverbKey =
      std::string(metadata::kBankParameterPrefix) + "reverbSend";
  std::string reverbSend = trackString(track, reverbKey.c_str());
  if (reverbSend.empty()) reverbSend = "0";

  const std::string captions = "Bank name,Reverb send (0 to 1)";
  const std::string values = sanitizeCaption(name) + "," + reverbSend;
  char buffer[1024] = {};
  std::snprintf(buffer, sizeof(buffer), "%s", values.c_str());
  if (!GetUserInputs("Sprout: Bank properties", 2, captions.c_str(), buffer,
                     static_cast<int>(sizeof(buffer)))) {
    return {true, "Sprout: bank properties unchanged."};
  }

  const std::vector<std::string> fields = splitCsv(buffer);
  if (fields.size() < 2) {
    return {false, "Sprout: the bank dialog returned an unexpected value."};
  }

  const auto trim = [](std::string value) {
    const std::size_t first = value.find_first_not_of(" \t");
    if (first == std::string::npos) return std::string{};
    const std::size_t last = value.find_last_not_of(" \t");
    return value.substr(first, last - first + 1);
  };

  const std::string newName = trim(fields[0]);
  const double newReverbSend = parseNumber(trim(fields[1]), -1);
  if (newName.empty()) {
    return {false, "Sprout: the bank name must not be empty."};
  }
  if (newReverbSend < 0 || newReverbSend > 1) {
    return {false, "Sprout: reverb send must be between 0 and 1."};
  }

  setTrackString(track, metadata::kBankNameKey, newName);
  setTrackString(track, reverbKey.c_str(), formatNumber(newReverbSend));
  if (GetSetMediaTrackInfo_String != nullptr) {
    GetSetMediaTrackInfo_String(track, "P_NAME",
                                const_cast<char*>(newName.c_str()), true);
  }
  return {true, "Sprout: bank \"" + newName + "\" updated (reverb send " +
                    formatNumber(newReverbSend) + ")."};
}

Result editPlaylist(MediaTrack* track) {
#ifdef _WIN32
  return editPlaylistDialog(track);
#else
  return editPlaylistText(track);
#endif
}

Result editScatter(MediaTrack* track) {
#ifdef _WIN32
  return editScatterDialog(track);
#else
  return editScatterText(track);
#endif
}

}  // namespace sprout::properties_ui

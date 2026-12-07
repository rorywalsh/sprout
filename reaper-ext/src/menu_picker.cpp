#include "menu_picker.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

#include "platform.h"
#include "reaper_api.h"

namespace sprout::menu_picker {
namespace {

constexpr int kSearchCommand = 9000;
constexpr std::size_t kSearchThreshold = 12;

std::string trim(const std::string& value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return value;
}

bool matches(const std::string& label, const std::string& filter) {
  return filter.empty() ||
         lower(label).find(lower(filter)) != std::string::npos;
}

std::string escapeAmpersands(const std::string& text) {
  std::string escaped;
  escaped.reserve(text.size());
  for (const char character : text) {
    if (character == '&') escaped.push_back('&');
    escaped.push_back(character);
  }
  return escaped;
}

/** Returns the visible index, -1 for Search, -2 for cancel. */
int showMenu(const std::vector<std::string>& items, int selected,
             bool allowSearch) {
  HMENU menu = CreatePopupMenu();
  if (menu == nullptr) return -2;

  int position = 0;
  if (allowSearch) {
    InsertMenu(menu, position, MF_BYPOSITION | MF_STRING, kSearchCommand,
               "Search...");
    position += 1;
    InsertMenu(menu, position, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    position += 1;
  }

  for (std::size_t index = 0; index < items.size(); index += 1) {
    const unsigned flags =
        MF_BYPOSITION | MF_STRING |
        (static_cast<int>(index) == selected ? MF_CHECKED : 0u);
    InsertMenu(menu, position, flags, static_cast<UINT_PTR>(index + 1),
               escapeAmpersands(items[index]).c_str());
    position += 1;
  }

  int x = 0;
  int y = 0;
  if (GetMousePosition != nullptr) GetMousePosition(&x, &y);
  const int command = TrackPopupMenu(
      menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN, x, y,
      0, GetMainHwnd != nullptr ? GetMainHwnd() : nullptr, nullptr);
  DestroyMenu(menu);

  if (command == 0) return -2;
  if (allowSearch && command == kSearchCommand) return -1;
  const int index = command - 1;
  if (index < 0 || static_cast<std::size_t>(index) >= items.size()) return -2;
  return index;
}

int showEntryMenu(const std::vector<Entry>& entries) {
  HMENU menu = CreatePopupMenu();
  if (menu == nullptr) return -1;

  int position = 0;
  for (const Entry& entry : entries) {
    if (entry.separator) {
      InsertMenu(menu, position, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
      position += 1;
      continue;
    }
    unsigned flags = MF_BYPOSITION | MF_STRING;
    if (!entry.enabled) flags |= MF_GRAYED;
    if (entry.checked) flags |= MF_CHECKED;
    InsertMenu(menu, position, flags, static_cast<UINT_PTR>(entry.id),
               escapeAmpersands(entry.label).c_str());
    position += 1;
  }

  int x = 0;
  int y = 0;
  if (GetMousePosition != nullptr) GetMousePosition(&x, &y);
  const int command = TrackPopupMenu(
      menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN, x, y,
      0, GetMainHwnd != nullptr ? GetMainHwnd() : nullptr, nullptr);
  DestroyMenu(menu);
  return command == 0 ? -1 : command;
}

}  // namespace

int choose(const std::string& title, const std::vector<Entry>& entries) {
  (void)title;
  if (entries.empty()) return -1;
  return showEntryMenu(entries);
}

int choose(const std::string& title, const std::vector<std::string>& items,
           int selected) {
  if (items.empty()) return -1;

  std::vector<std::size_t> visible(items.size());
  std::iota(visible.begin(), visible.end(), 0);
  std::string filter;

  for (;;) {
    std::vector<std::string> labels;
    labels.reserve(visible.size());
    for (const std::size_t index : visible) labels.push_back(items[index]);

    int checked = -1;
    if (selected >= 0) {
      const auto found = std::find(visible.begin(), visible.end(),
                                   static_cast<std::size_t>(selected));
      if (found != visible.end()) {
        checked = static_cast<int>(std::distance(visible.begin(), found));
      }
    }

    const bool allowSearch =
        visible.size() > kSearchThreshold || !filter.empty();
    const int result = showMenu(labels, checked, allowSearch);
    if (result == -2) return -1;
    if (result >= 0 && static_cast<std::size_t>(result) < visible.size()) {
      return static_cast<int>(visible[static_cast<std::size_t>(result)]);
    }

    // Search...
    char buffer[1024] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", filter.c_str());
    if (GetUserInputs == nullptr ||
        !GetUserInputs("Sprout: search", 1, "Filter", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      continue;
    }
    filter = trim(buffer);

    std::vector<std::size_t> next;
    for (const std::size_t index : visible) {
      if (matches(items[index], filter)) next.push_back(index);
    }
    if (next.empty()) {
      ShowMessageBox(("Sprout: no match for \"" + filter + "\".").c_str(),
                     title.c_str(), 0);
      continue;
    }
    visible.swap(next);
  }
}

}  // namespace sprout::menu_picker

#pragma once

#include <string>
#include <vector>

namespace sprout::menu_picker {

/**
 * Show a native popup menu at the mouse (a dropdown, on both REAPER/SWELL and
 * Windows). Long lists get a "Search..." entry so provider parameter lists stay
 * searchable. Returns the selected index, or -1 when cancelled.
 */
int choose(const std::string& title, const std::vector<std::string>& items,
           int selected = -1);

/** One entry in a command menu; disabled entries can act as headers. */
struct Entry {
  std::string label;
  int id = 0;
  bool enabled = true;
  bool separator = false;
  bool checked = false;
};

/** Show a command menu. Returns the selected entry id, or -1 when cancelled. */
int choose(const std::string& title, const std::vector<Entry>& entries);

}  // namespace sprout::menu_picker

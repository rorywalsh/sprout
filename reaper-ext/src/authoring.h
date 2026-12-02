#pragma once

#include <string>

namespace sprout::authoring {

struct CreationResult {
  bool ok = false;
  std::string message;
};

/** Append a top-level bank folder with a generated id and name (T067, T082). */
CreationResult createBank();

/** Append an event folder inside the target bank; `type` is `action` or `timeline`. */
CreationResult createEvent(const std::string& type);

}  // namespace sprout::authoring

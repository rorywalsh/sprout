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

/** Assign the selected (or cursor) regions to the selected timeline event (T069). */
CreationResult assignSegments();

/** Flip `SPROUT_SEGMENT_LOOP` on the selected (or cursor) regions. */
CreationResult toggleSegmentLoop();

/** Make the selected (or cursor) region the event's start segment. */
CreationResult setStartSegment();

/** Remove segment metadata from the selected (or cursor) regions. */
CreationResult clearSegments();

/**
 * Assign missing stable ids and slugs to events, layers and variations (T070).
 * Existing values are never rewritten; duplicates and invalid values are left
 * for the inspector to report.
 */
CreationResult prepareStableIds();

/** Repaint every bank, event and layer track from ui/sprout.css. */
CreationResult applyPaletteColours();

}  // namespace sprout::authoring

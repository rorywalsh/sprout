#pragma once

// REAPER does not read CSS, so these RGB values mirror the named colours in
// ui/sprout.css. Keep the two files in sync.
namespace sprout::palette {

// Bank folder tint.
constexpr int kBankR = 107;
constexpr int kBankG = 114;
constexpr int kBankB = 128;

// Shared event accent (--accent, rgb(0, 172, 208)).
constexpr int kEventR = 0;
constexpr int kEventG = 172;
constexpr int kEventB = 208;

// Non-focused track tint applied by the workspace (--dim-track).
constexpr int kDimTrackR = 24;
constexpr int kDimTrackG = 29;
constexpr int kDimTrackB = 34;

}  // namespace sprout::palette

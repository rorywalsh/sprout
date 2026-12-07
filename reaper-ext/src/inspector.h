#pragma once

#include <string>

#include "platform.h"

namespace sprout::inspector {

struct Result {
  bool ok = false;
  std::string message;
};

/** Last touched track, or the first selected track. */
MediaTrack* activeTrack();

/** Track under the mouse, falling back to activeTrack(). For context menus. */
MediaTrack* trackUnderMouse();

bool isBank(MediaTrack* track);
/** True for an event or group folder that can own bank FX. */
bool isBankFxHost(MediaTrack* track);
bool isPlaylistLayer(MediaTrack* track);
bool isScatterLayer(MediaTrack* track);
bool isInsideEvent(MediaTrack* track);

/** Edit the enclosing bank's name and bank-scoped reverb send. */
Result editBank(MediaTrack* track);

/** Edit the canonical bank FX chain on an event or group folder. */
Result editBankFx(MediaTrack* track);

/** Edit provider-backed extension FX on an event or group folder. */
Result editExtensionFx(MediaTrack* track);

/** True for a bank, event or group folder that can own runtime parameters. */
bool isRuntimeParameterHost(MediaTrack* track);

/** Manage typed runtime parameters on a bank, event or group folder. */
Result editRuntimeParameters(MediaTrack* track);

/** Edit playlist mode/cooldown/avoid-repeat and per-variation weights. */
Result editPlaylist(MediaTrack* track);

/** Edit scatter rate/jitter/counts/randomisation and cooldown. */
Result editScatter(MediaTrack* track);

}  // namespace sprout::inspector

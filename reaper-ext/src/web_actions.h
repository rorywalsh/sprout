#pragma once

#include <choc/containers/choc_Value.h>

#include "platform.h"

namespace sprout::web_actions {

/** Serialise the runtime-parameter editor state for the selected track. */
choc::value::Value parametersState(MediaTrack* track);

/** Selected bank/event/group context. */
choc::value::Value contextState(MediaTrack* track);

/** State for the web bank-properties editor. */
choc::value::Value bankState(MediaTrack* track);

/** Update bank name and reverb send. */
choc::value::Value updateBank(MediaTrack* track,
                              const choc::value::ValueView& payload);

/** Installed runtime profiles and the current capability selection. */
choc::value::Value runtimeProfileState();

/** Select None, an installed profile, or a file path. */
choc::value::Value selectRuntimeProfile(const choc::value::ValueView& payload);

/** Prompt for a capability JSON file and select it. */
choc::value::Value chooseRuntimeProfileFile();

/** Banks, warnings and the default destination for the export page. */
choc::value::Value exportBanksState();

/** Prompt for an export destination folder. */
choc::value::Value chooseExportDestination();

/** Run an export from the web page. */
choc::value::Value runExportBanks(const choc::value::ValueView& payload);

/** All events in the current project, grouped by bank, plus the active event. */
choc::value::Value eventListState(MediaTrack* track);

/**
 * Collapse every bank/event folder except the requested event, open the
 * selected event and select/scroll to it. Restorable with showAllEvents().
 */
choc::value::Value focusEvent(MediaTrack* track,
                              const choc::value::ValueView& payload);

/** Select a layer track inside the focused event so its editor can open. */
choc::value::Value focusLayer(MediaTrack* track,
                              const choc::value::ValueView& payload);

/** Restore the folder-collapse state captured before focusEvent(). */
choc::value::Value showAllEvents(MediaTrack* track);

/** Add a parameter from a web payload; returns the new state or an error. */
choc::value::Value addParameter(MediaTrack* track,
                                const choc::value::ValueView& payload);

/** Update an existing parameter by id; returns the new state or an error. */
choc::value::Value updateParameter(MediaTrack* track,
                                   const choc::value::ValueView& payload);

/** Create a standard FX on the selected event/group; returns the new state. */
choc::value::Value addStandardFx(MediaTrack* track,
                                 const choc::value::ValueView& payload);

/** State for the web Standard FX editor. */
choc::value::Value standardFxState(MediaTrack* track);

/** State for the web Provider FX editor. */
choc::value::Value providerFxState(MediaTrack* track);

/** Add a provider FX instance to the selected event/group. */
choc::value::Value addProviderFx(MediaTrack* track,
                                 const choc::value::ValueView& payload);

/** Update a provider FX instance by id. */
choc::value::Value updateProviderFx(MediaTrack* track,
                                    const choc::value::ValueView& payload);

/** Remove a provider FX instance by id. */
choc::value::Value removeProviderFx(MediaTrack* track,
                                    const choc::value::ValueView& payload);

/** State for the web event-properties editor. */
choc::value::Value eventState(MediaTrack* track);

/** Update event-level properties such as the retrigger cooldown. */
choc::value::Value updateEvent(MediaTrack* track,
                               const choc::value::ValueView& payload);

/** State for the web scatter editor on the selected scatter layer. */
choc::value::Value scatterState(MediaTrack* track);

/** Update scatter spawn, randomisation, concurrency and cooldown fields. */
choc::value::Value updateScatter(MediaTrack* track,
                                 const choc::value::ValueView& payload);

/** State for the web playlist editor on the selected playlist layer. */
choc::value::Value playlistState(MediaTrack* track);

/** Update playlist mode/cooldown/avoid-repeat and per-variation weights. */
choc::value::Value updatePlaylist(MediaTrack* track,
                                  const choc::value::ValueView& payload);

/** Update a standard FX processor by id. */
choc::value::Value updateStandardFx(MediaTrack* track,
                                    const choc::value::ValueView& payload);

/** Remove a standard FX processor by id. */
choc::value::Value removeStandardFx(MediaTrack* track,
                                    const choc::value::ValueView& payload);

/** Remove a parameter by id; returns the new state or an error. */
choc::value::Value removeParameter(MediaTrack* track,
                                   const choc::value::ValueView& payload);

}  // namespace sprout::web_actions

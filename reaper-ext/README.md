# Sprout REAPER extension

Native C++ front-end (plan.md §8.1). It registers a Sprout browser, layout inspector and creation
actions, and opens a dockable window. Metadata round-trip, layers, preview and export follow in
T068–T086.

## Build

Requirements: CMake 3.20+, a C++17 compiler, and network access on the first configure (the pinned
SDK headers and WDL/SWELL are fetched then).

```sh
# macOS (universal)
cmake -S reaper-ext -B build/native -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build/native --config Release
ctest --test-dir build/native -C Release --output-on-failure

# Windows (MSVC x64)
cmake -S reaper-ext -B build/native -A x64
cmake --build build/native --config Release
ctest --test-dir build/native -C Release --output-on-failure
```

Outputs:

- macOS: `build/native/reaper_sprout.dylib`
- Windows: `build/native/Release/reaper_sprout.dll`

On developer machines the post-build step copies the artifact into the current user's
`REAPER/UserPlugins` directory automatically:

- macOS: `~/Library/Application Support/REAPER/UserPlugins/`
- Windows: `%APPDATA%\REAPER\UserPlugins\`

A successful configure prints `Sprout: post-build install enabled -> <path>` and a successful build
prints `-- Sprout: installed <path>`. If configure instead warns that `SPROUT_REAPER_USER_PLUGINS`
is empty, the copy is disabled and the extension will **not** appear in REAPER.

CI skips this. To disable it locally, configure with
`-DSPROUT_REAPER_USER_PLUGINS=`; to target another REAPER install, pass that path. Note that CMake
caches the first value: passing the empty option once keeps it empty on later configures. Restore
the default (or set a different path) explicitly:

```sh
cmake -S reaper-ext -B build/native -A x64 \
  -DSPROUT_REAPER_USER_PLUGINS="$APPDATA/REAPER/UserPlugins"
```

A running REAPER on Windows can lock the DLL — the build warns and continues; close REAPER and
rebuild to update it.

The build downloads `reaper_plugin.h`, `reaper_plugin_functions.h` and a pinned WDL commit. Hashes
and the commit are in `cmake/FetchDependencies.cmake`; updating them is a reviewed change (T12).

## Load it in REAPER

The build normally installs the artifact into the per-user plug-ins folder:

- macOS: `~/Library/Application Support/REAPER/UserPlugins/reaper_sprout.dylib`
- Windows: `%APPDATA%\REAPER\UserPlugins\reaper_sprout.dll`

If the build did not install it (see the configure warning above), copy
`build/native/reaper_sprout.dylib` / `build/native/Release/reaper_sprout.dll` there by hand.
The extension is **64-bit only**, so it must match a 64-bit REAPER.

Restart REAPER. On load the extension logs a line to the REAPER console (**View → Show console**),
for example:

```
Sprout native 0.1.0-t084b (Windows, x64): extensions menu available, dock window available, actions ...
```

Open **Extensions → Sprout browser** (or run the `Sprout: Show browser` action). The dock opens with
the placeholder window. `DockWindowAddEx` is preferred; the older `DockWindowAdd` is used when the
newer function is absent.

The window is added as a tab in REAPER's **Docker**. If it is not visible, open the View menu and
choose to show the docker at the bottom of the main window (or the equivalent docked-window toggle
for your REAPER version); the tab is named **Sprout**.

Open **Extensions → Sprout: Inspect layout** to dump the detected authoring tree to the REAPER
console. A hand-built project follows this shape:

```
Top-level folder                 = bank
  Folder inside the bank         = event (action or timeline)
    Folder inside the event      = group
    Track inside event/group     = layer
      Fixed lanes with items     = playlist variations (one item per lane)
      Items on an ordinary track = source items / scatter pool
```

Example output:

```
Sprout layout: 1 bank(s)
  bank "Core" [bank_core]
    event "Footstep" (action) [evt_footstep]
      layer "lyr_gravel": playlist, 8 lane(s)
      group "Distance"
        layer "lyr_soft": items, 3 item(s)
  warnings:
    - event "Ambience" has no type; treating it as an action event
```

## Creating banks and events

- **Sprout: Create bank** appends a top-level bank folder with a generated UUIDv7 id, a name
  (`Bank 1`, …) and a neutral colour.
- **Sprout: Create action event** / **Create timeline event** append an event folder inside the
  target bank. The selected bank is used when the selection is inside one, otherwise the last bank.
  Action events are amber, timeline events teal, and names start with `Action`/`Timeline`, so colour
  is not the only signal.
- IDs and names live in `P_EXT` (`SPROUT_BANK_ID`, `SPROUT_BANK_NAME`, `SPROUT_EVENT_ID`,
  `SPROUT_EVENT_TYPE`). The edit cursor moves to sample 0 and the new track is selected.

New events can only be appended to the **last** bank for now; insertion into arbitrary positions
arrives with the layer/group tools. Empty banks and events are represented as ordinary (non-folder)
tracks until they gain children, and the parser accepts both shapes. Run **Sprout: Inspect layout**
after creating a bank and an event to confirm the tree.

## Metadata

Metadata is stored in REAPER's `P_EXT` state using the same canonical keys the exporter emits
(EXP-5, EXP-26). There is no second, hidden representation:

| Scope | Key | Meaning |
| :--- | :--- | :--- |
| Bank | `SPROUT_BANK_ID` | Stable generated id, unique across the export set |
| Bank | `SPROUT_BANK_NAME` | Human bank name used for the slug and `bank.json` |
| Bank | `SPROUT_PARAM_<name>` | Bank-scoped parameter value; `reverbSend` is exported in v1 |
| Event | `SPROUT_EVENT_ID` | Stable generated id, unique within its bank |
| Event | `SPROUT_EVENT_TYPE` | `action` or `timeline` |
| Event | `SPROUT_EVENT_SLUG` | Stable export slug, unique within the bank |
| Event | `SPROUT_START_SEGMENT` | Segment id the timeline starts in |
| Event | `SPROUT_SEGMENT_ID:<guid>` | Segment id for the region with that GUID (braces stripped) |
| Event | `SPROUT_SEGMENT_LOOP:<guid>` | `0` or `1` for that region |
| Event/Group | `SPROUT_FX` | Canonical bank FX chain: `id\|type\|bypass\|k=v,...` per processor, separated by `;` |
| Group | `SPROUT_GROUP_ID` | Stable group id used by `layer.groupId` |
| Group | `SPROUT_GROUP_ID` | Stable generated id for a group folder, unique within the event |
| Event/Group | `SPROUT_FX` | Canonical bank FX chain: `id\|type\|bypass\|k=v,k=v` per processor, `;` between processors |
| Event/Group | `SPROUT_EXT_FX` | Custom extension FX: `id\|vendor\|provider\|bypass\|k=v,k=v` per processor, `;` between processors |
| Layer | `SPROUT_LAYER_ID` | Stable generated id, unique within the event |
| Layer | `SPROUT_LAYER_SLUG` | Stable export slug, unique within the event |
| Layer | `SPROUT_PLAYLIST_MODE` | `random`, `shuffle`, `round_robin` or `concurrent` |
| Layer | `SPROUT_PLAYLIST_COOLDOWN` | Playlist cooldown in seconds |
| Layer | `SPROUT_PLAYLIST_AVOID_REPEAT` | `1` or `0` |
| Layer | `SPROUT_SCATTER_RATE` | Spawns per second |
| Layer | `SPROUT_SCATTER_RATE_RANDOM` | Interval jitter fraction, 0..1 |
| Layer | `SPROUT_SCATTER_MAX_COUNT` | Per-pass spawn cap, 0 = unlimited |
| Layer | `SPROUT_SCATTER_MAX_CONCURRENT` | Concurrent spawn cap |
| Layer | `SPROUT_SCATTER_PAN_SPREAD` | Random pan range, 0..1 |
| Layer | `SPROUT_SCATTER_GAIN_RANDOM_DB` | Downward gain jitter in dB |
| Layer | `SPROUT_SCATTER_PITCH_RANDOM` | Pitch jitter in semitones |
| Layer | `SPROUT_SCATTER_COOLDOWN` | Spawn cooldown in seconds |
| Layer | `SPROUT_SCATTER_AVOID_REPEAT` | `1` or `0` |
| Variation (item) | `SPROUT_VARIATION_ID` | Stable generated id, unique within the layer |
| Variation (item) | `SPROUT_VARIATION_SLUG` | Stable export slug, unique within the layer |
| Variation (item) | `SPROUT_VARIATION_WEIGHT` | Playlist weight, greater than zero |
| Variation (item) | `SPROUT_VARIATION_COOLDOWN` | Per-variation cooldown override |

Values are validated on load and reported against the named track or region; nothing is repaired
silently. Invalid ids, an unknown event type, and duplicate bank/event ids are **errors** that block
export. A missing bank name falls back to the track name and a missing event type falls back to
`action`, each with an explicit warning. Segment metadata lives on the event track because REAPER
regions have no `P_EXT` state; region names and bounds are still read live from REAPER.

**Sprout: Bank properties...** edits the selected bank folder's name and its `reverbSend` value
(0..1). The value is stored as `SPROUT_PARAM_reverbSend` and exported as that bundle's bank
parameter, so two banks can ship different defaults. The bank name is also written back to the track
name for clarity; the stable `bankId` never changes.

**Sprout: Bank FX...** edits the canonical FX chain on an event or group folder. The command prompt
accepts `add <type>`, `edit <n>`, `remove <n>`, `up <n>`, `down <n>`, `clear` and `done`; adding a
processor prompts for its type and legal parameters. The chain is stored as `SPROUT_FX` and exported
as `event.fx` or `groups[].fx`; it is skipped during the bounce.

Preview maps each canonical processor to a registered preview provider and reports the result
(fidelity and tolerance) in the Sprout console. The built-in registry is versioned and content-hash
pinned: it covers the nine core types with stock REAPER approximations (ReaEQ for filters and gain,
ReaComp for compression, ReaDelay for delay), and a registered JSFX or Cabbage provider can override a
type at higher fidelity. Unknown types are reported `unsupported` and never guessed; arbitrary
VST/CLAP plugins are never used (EXP-18, EXP-32, EXP-33).

Preview then checks each event/group folder's **actual** REAPER FX names against the registry and
reports every processor as `present` (with the matched plugin), `missing` (naming the plugin to add) or
`unsupported`, and flags any folder FX that match no registered provider. It only reads FX names: it
never auto-loads a plugin and never modifies the project (EXP-19). The folder's registered plugin is
the audible preview representation.

Custom extension FX are declared in `SPROUT_EXT_FX` on the event or group folder and exported under
`extensions.<vendor>.fx` as a provider id plus declared public parameters — never a plugin path,
VST/CLAP id or raw plugin state (EXP-33). Preview resolves the provider id through the same registry
and reports its fidelity; an unregistered provider is reported `unsupported` and is never loaded.

**Sprout: Prepare stable IDs** also adopts hand-built projects: it assigns missing bank, event and
group ids, writes the bank name from the track name, and defaults a missing event type to `action`
(or `timeline` when a start segment is present). Run it once before rendering or exporting.

Ids and slugs are never derived from names once assigned. **Sprout: Prepare stable IDs** fills in any
missing event/layer/variation id and slug, plus a group id for each event's group folder, resolving
collisions with `-2`, `-3`, … within the bank, event or layer. Re-running it is safe: existing values
are left untouched. Renaming a track or item afterwards does not change its exported id or filename.

This is the manual acceptance step for T067/T068: create a bank and both event types, optionally
hand-edit a key to a bad value, then inspect the layout and confirm the console names the exact
problem. CI builds both targets and runs the metadata, layout and model tests.

## Segments (timeline events)

REAPER regions are the only source of segment times (EXP-4). The workflow is:

1. Draw a region for each segment over the event's timeline.
2. Select a track inside the timeline event (a layer track is fine), then select one or more regions
   — or put the edit cursor inside a region.
3. Run **Sprout: Assign selected region as segment**. A segment id is generated from the region name,
   collision-checked within the event, and the first assignment also becomes the start segment.
4. Use **Sprout: Toggle segment loop** and **Sprout: Set start segment** to finish the graph;
   **Sprout: Clear segment** removes the mapping for the chosen region.

Segment ids and loop flags are stored on the event track, keyed by region GUID. Region names, start
and end stay in REAPER, so moving or renaming a region updates the segment without editing metadata.
**Sprout: Inspect layout** prints the segments and validates them: overlapping regions, duplicate
segment ids, an unknown start segment, and regions assigned to more than one event are reported
against the event and region. Unassigned regions are listed as warnings when the project has a
timeline event.

The modern region API is resolved at load. REAPER 7.34 and older fall back to the legacy marker
APIs: regions are then chosen by the edit cursor (those builds have no region-selection query), but
assignment, loop flags, the start segment and validation all work the same.

## Rendering to staging (T071)

T071 stages one bank at a time so export can be tested locally without touching a destination:

1. Run **Sprout: Prepare stable IDs** once.
2. Select a track inside the bank (or leave no selection to use the last bank).
3. Run **Sprout: Render bank to staging**.

The staging root is `build/export-staging` under REAPER's working directory; override it with
`SPROUT_STAGING_ROOT=/path/to/staging`. `build/` is already git-ignored. Output is:

```
<root>/<bank-slug>/audio/<event>__<layer>__<variation>.wav
<root>/<bank-slug>/staging.txt
```

Each WAV is 48 kHz, 24-bit PCM, written from the variation's active take and verified by re-reading
its header. A non-looping item stages the source up to the item length; a looping item repeats the
source to fill the item length. Identical sources within the bank are staged once and counted as
deduplicated. No tail padding or normalisation is applied.

**Layer-track and take FX are baked** with REAPER's stock **Apply track/take FX to items** action, in
one undo block that restores the item, its takes, gain and selection. Item and take gain are
neutralised for the bake because the bank carries those as layer/variation gain. This excludes
master FX and track sends.

**Group and event folder FX are declarative bank FX** (EXP-31): they are written to `bank.json` as
`groups[].fx` / `event.fx` and are **not** baked, so the bounce is dry and an effect is never applied
twice. The canonical chain is declared in `SPROUT_FX` on the event or group folder track as
`id|type|bypass|k=v,k=v` per processor, processors separated by `;` (for example
`fx_lp|lowpass|0|cutoffHz=800,q=0.707`). The REAPER plugin on the folder is only a preview
representation; export reads the declared chain, never the plugin's state (EXP-32). A folder track
carrying a REAPER plugin but no `SPROUT_FX` therefore exports no bank FX. FX on a **bank** folder have
no v1 scope and block export.

## Exporting banks (T072)

**Sprout: Export banks...** opens the export prompt:

1. **Banks** — comma-separated slugs, or empty for all. Slugs are the stable bank names shown by
   **Inspect layout**.
2. **Format** — `wav` in this slice. Compressed formats are accepted by the plan but not encoded yet.
3. **Overwrite existing** — `no` by default. If any destination `<root>/<slug>` already exists, the
   export writes nothing. Choosing `yes` shows a second confirmation; only then are those bundle
   directories replaced.
4. Pick the destination root in the folder dialog.

The export renders each selected bank into `build/export-staging`, writes `bank.json`, `audio/` and
`staging.txt`, then validates each manifest and every staged WAV before touching the destination.
All selected banks are staged and validated first; publishing then swaps them as a set with backups
and rollback, preserving unrelated files in each bundle directory. A failure in any bank leaves the
previous set untouched.

The gate checks every staged bank (manifest parseability, non-empty events, 48 kHz WAV headers), then
the set as a whole (case-insensitive slug and cross-bank `bankId` uniqueness) before the atomic swap.
The manifest now covers bank parameters, groups (`groups[]` plus `layer.groupId`) and scatter layers; a scatter
layer's `duration` is the event span (its segment range for a timeline, the content end for an
action), matching preview. Event and group FX are written as `event.fx` / `groups[].fx`, and custom
extension FX under `extensions.<vendor>.fx` (the FX inspector is T084b, the preview-provider registry
T084c and custom extension FX T084d). Wiring the shared conformance validator into the gate is still
pending T073. Unsupported layouts block with a message rather than writing a partial bundle.

A successful export also writes `<destination>/sprout-export-report.txt`: tool version, timestamp,
destination, format, set totals, per-bank events/layers/variations/segments, voice budget, size,
within-bank duplicate savings, the cross-bank shared-audio cost (with the files involved), FX baked
count and project warnings. Bundles are self-contained, so cross-bank duplication is rendered in every
bundle and reported rather than shared. A subset export publishes only the selected banks and leaves
every other bundle on disk untouched.

Exports are reproducible (EXP-8, AC-6): the same project state and settings produce a byte-identical
bundle. Everything downstream of REAPER's PCM decode is pure — the WAV writer, `bank.json`,
`staging.txt` and the publish step carry no timestamps or provenance — so `tests/export_tests.cpp`
verifies that two bundles generated from the same source tree match byte-for-byte, audio included.
REAPER's own decode is pinned to a documented minimum version; see plan.md §8.5.

## Preview conduct (T075)

Preview uses REAPER's transport; it does not create a second player:

1. Select a track inside the event to preview.
2. Run **Sprout: Preview event**.
   - Tracks belonging to every other event are muted; the target event folder is unmuted.
   - Non-event tracks (buses, returns, reference tracks) are never touched.
   - For a timeline event, the loop range and cursor move to its start segment.
   - For an action event, the loop covers the event's content span so the preview is audible.
   - If transport is stopped, preview starts playback automatically.
3. Use **Sprout: Preview jump to region** to loop/seek to the selected region, or to the region under
   the edit cursor. With no region it returns to the event's start segment.
4. Run **Sprout: Stop preview** to restore every mute, the previous loop range, repeat state and
   cursor; playback is stopped if preview started it.

Pressing Space with a track inside an event selected starts the preview when the transport is
stopped, so the usual transport key auditions the event without a separate command. The same Space
(REAPER's **Transport: Play/Stop** or **Transport: Play**) ends the preview and restores every mute,
loop and cursor while it is active. This hook is keyboard-only, so the transport Play button keeps its
normal behaviour. The preview action is registered as a toggle, so a REAPER toolbar button stays lit
while a preview is active and turns off when preview ends. Starting playback again does not restart
preview.

Preview identifies events structurally, exactly like the inspector: a depth-1 folder inside a bank is
an event even when it has no `SPROUT_EVENT_ID` yet. Stable IDs are required for export, not for
preview.

The console reports the event name, how many other tracks were isolated, the loop range and whether
playback started. If you see no change, check that the selected track is inside an event and that the
console line is not an error.

Playlist layers are switched from the shared C++ selection model on every loop pass: weights,
cooldown and `avoidImmediateRepeat` come from the layer/variation `P_EXT` keys above. The active
fixed lane changes to the selected variation and the console logs the pick, for example:

```
Sprout: playlist "Footsteps", layer cooldown 1.00 s: soft x2.00 / 1.00 s, medium x1.00 / 1.50 s, hard x1.00 / 1.00 s
Sprout: preview pass 2 at 0.80 s, layer "Footsteps" -> hard
Sprout: preview pass 3 at 1.60 s, layer "Footsteps" -> medium
```

Cooldown is measured from each variation's last start. A cooldown shorter than the loop span cannot
prevent the next pass, and when every candidate is still cooling the shared model ignores the
cooldown (PLA-9); the pass log then ends with
`(cooldown override: all candidates cooling)`. The startup line shows the effective cooldown for
every variation, so it is easy to see whether an override is being applied.

In `shuffle`, each variation is dealt once per cycle, so a cooldown may not change the audible order
until the cycle wraps. Use `random` mode with a cooldown longer than the loop span to hear the
cooldown directly.

Lane play states are saved on preview start and restored on stop. `concurrent` playlists keep all
variations playing.

Scatter layers are **realised**: the authored pool items are muted, the shared scatter planner runs
for the current pass and one temporary item is placed per spawn with its pan, gain and pitch. The
console logs every spawn. **Sprout: Preview scatter settings...** changes the preview seed and spawn
rate and re-realises immediately; rate 0 produces no items and the layer is silent. Stopping preview
deletes every realised item and restores the pool mutes.

### Preview render (T078)

Preview escalates only as far as the event needs: **conduct** (REAPER transport, isolation, loop, lane
switching) for actions and simple timelines, **realise** (scatter items), then **render** for
crossfaded jumps and for parameters that cannot be mapped to a live REAPER control. The portable
renderer plans the segment window, derives a cache key from `(segment, parameter-set, seed)`, and
applies an equal-power crossfade so a jump is click-free (asserted by the discontinuity test). Preview
also logs the residual approximations it always makes: no 3D placement, bank FX approximated through
the provider registry, and playlist cooldown/shuffle state from a fresh seed.

Wiring the REAPER render/playback path for crossfaded jumps and non-mappable parameters is the
remaining step (T078).

### Track context menu

Right-click a layer track in the track control panel to edit its runtime settings without JSON:

- **Sprout: Playlist properties...** — mode (`random`, `shuffle`, `round_robin`, `concurrent`),
  layer cooldown, avoid-repeat, and per-variation weight/cooldown. Pick a variation from the
  selector; **Use layer cooldown** leaves that variation inheriting the layer value.
- **Sprout: Scatter properties...** — spawn rate, rate jitter, max count/concurrent, pan spread,
  gain/pitch randomisation, cooldown and avoid-repeat.
- **Sprout: Preview event** / **Sprout: Stop preview** — when the track is inside an event.

The same dialogs are available under **Extensions > Sprout**. On Windows they are slider windows:
drag a trackbar or type an exact value in its number field, then **Apply**. **Revert** restores the
values from when the window opened; **Close** discards changes. Values are validated before anything
is written and changes go straight to `P_EXT`. If a preview is running it restarts so the new
playlist or scatter settings apply immediately. Without an active preview the edits simply update
the project for the next run.

macOS currently uses the text prompt for the same fields (slider parity is tracked as T077c).

## The extension is missing from REAPER

Check these in order:

1. **Did the build install it?** Configure must print
   `Sprout: post-build install enabled -> <path>` and the build must print
   `-- Sprout: installed <path>`. If configure warned that `SPROUT_REAPER_USER_PLUGINS` is empty,
   the copy is disabled — reconfigure with an explicit path (see Build). The empty value is cached,
   so fixing it requires passing the path again.
2. **Is the file there?** `%APPDATA%\REAPER\UserPlugins\reaper_sprout.dll` on Windows,
   `~/Library/Application Support/REAPER/UserPlugins/reaper_sprout.dylib` on macOS.
3. **Did REAPER restart?** Plug-ins load only at startup. Close REAPER fully before rebuilding so
   Windows can replace a locked DLL.
4. **64-bit?** The artifact is x64 (macOS: universal). A 32-bit REAPER cannot load it.
5. **Console output:** **View → Show console** should show the `Sprout native ...` line. Nothing
   there means REAPER did not find or load the file.
6. **Menu:** the actions live under **Extensions**.

## Layers, variations and gain

Layers and lanes are different things, and the difference controls where gain lives:

- A **layer** is a child track inside the event folder. Each layer has its own fader, pan and FX;
  export maps track volume/pan to `layer.gainDb` / `layer.pan` (LAY-4). The event folder fader is
  event-level gain.
- A **variation** is an item on a fixed lane of a layer track. Item (take) volume is the variation's
  own `gainDb`.
- Lanes are **alternatives**, not simultaneous content: one variation plays per pass. A multi-stem
  bed is therefore one child track per stem, not four lanes on one track.

The inspector classifies a layer from its items:

- one item on an ordinary track → `audio`
- several items on an ordinary track → `scatter` pool
- items in fixed lanes → `playlist`, one variation per lane

Run **Sprout: Prepare stable IDs** once the tree is authored. It assigns ids and export slugs to
events, layers and variations and resolves collisions; afterwards, renaming a track or item leaves
the exported id and filename unchanged. **Sprout: Inspect layout** warns when a slug is missing,
invalid or duplicated, and when a layer has no audio or a lane has more than one item.

`test-project/sprout-timeline.rpp` is a four-stem timeline event built this way; open it and run
**Sprout: Inspect layout** to see four layers. `test-project/sprout-layout.rpp` shows the playlist
case, with three variations in fixed lanes on one layer. `test-project/sprout-segments.rpp` focuses
on a three-segment timeline graph with a loop and a gap.

## Layout

| Path | Purpose |
| :--- | :--- |
| `src/entry.cpp` | Entry point, action/menu registration, capability logging |
| `src/authoring.cpp` | Bank/event creation, segment assignment and stable id preparation |
| `src/ui.cpp` | Placeholder dock window (SWELL on macOS, Win32 on Windows) |
| `src/capabilities.cpp` | Platform and architecture probes |
| `src/model/` | Portable bank model: loading, selection, scatter, transport, envelopes |
| `src/metadata/` | Canonical metadata keys, validation and serialise/deserialise round-trip |
| `src/export/` | Portable 24-bit WAV writer/verifier, content hash and staging paths |
| `src/export_reaper.cpp` | REAPER source staging: 48 kHz conversion, dedupe, header verification |
| `src/layout/` | Portable authoring-layout parser (banks, events, segments, layers, variations) |
| `src/reaper_layout.cpp` | REAPER track, region and item snapshot adapter |
| `tests/model_tests.cpp` | Model checks against the conformance fixtures |
| `tests/metadata_tests.cpp` | Metadata key rules, validation messages and round-trip |
| `tests/export_tests.cpp` | WAV header round-trip, damage rejection, hashing, naming and export reproducibility |
| `tests/layout_tests.cpp` | Layout checks for banks, events, segments, groups and lanes |
| `cmake/FetchDependencies.cmake` | Pinned SDK/WDL fetches |
| `.github/workflows/native.yml` | macOS universal + Windows MSVC matrix |

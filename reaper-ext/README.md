# Sprout REAPER extension

Native C++ front-end (plan.md §8.1). It registers a Sprout browser, layout inspector and creation
actions, and opens a dockable window. Metadata round-trip, layers and export follow in T068–T086.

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

Open **Extensions → Sprout browser** (or run the `Sprout: Show browser` action). On Windows and
macOS the dock hosts the shared web workspace (WebView2 / WKWebView). It follows the selected REAPER
track: selecting a layer resolves to its owning event or group, the header updates, and the open
Parameters or Standard FX page reloads for the new context. `DockWindowAddEx` is preferred; the older
`DockWindowAdd` is used when the newer function is absent.

The window is added as a tab in REAPER's **Docker**. Drag the tab anywhere you like; REAPER remembers
the layout. If the tab is not visible, open the View menu and show the docker; the tab is named
**Sprout**.

The workspace header has an **Event** dropdown. Each entry starts with `[Action]` or `[Timeline]`,
and the context line repeats the type. Selecting an event collapses the other bank/event
folders, opens the selected event and its groups, then selects and scrolls to its folder. It also
mutes every track outside that event so REAPER timeline playback auditions only the selected event.
The non-event track panels are tinted dark and their mixer strips are hidden; **All events** restores
the original track colours, mute state, folder state and mixer strips.

The workspace and the Sprout Player share the design tokens, host bridge and small UI helpers from
`ui/` (`sprout.css`, `host.js`, `components.js`). They are inlined into both pages at build time, so
the workspace has no runtime stylesheet dependency and the plugin keeps working from its bundle
resources.

Open **Extensions → Sprout: Inspect layout** to dump the detected authoring tree to the REAPER
console. A hand-built project follows this shape:

```
Top-level folder                 = bank
  Folder inside the bank         = event (action or timeline)
    Folder inside the event      = group
    Track inside event/group     = layer
      Fixed lanes with items     = playlist variations or scatter pool
                                   (scatter marked by SPROUT_SCATTER_*)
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

The create actions live in the Sprout workspace. The actions remain registered so they can be
assigned to shortcuts or toolbars, but they are no longer in the Extensions menu.

- **Create bank** appends a top-level bank folder with a generated UUIDv7 id, a name
  (`Bank 1`, …) and a neutral colour.
- **Create action event** / **Create timeline event** append an event folder inside the
  target bank. The selected bank is used when the selection is inside one, otherwise the last bank.
  Both event types use the shared Sprout accent colour; the type is shown by its name prefix and by
  the workspace event picker.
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
| Event | `SPROUT_EVENT_DEFAULT_CROSSFADE` | Jump crossfade in seconds (default 0.05; `0` = hard switch) |
| Event | `SPROUT_EVENT_EDGE_FADE` | Click-safe edge fade in seconds, 0..0.1 (default 0.005) |
| Event | `SPROUT_START_SEGMENT` | Segment id the timeline starts in |
| Event | `SPROUT_SEGMENT_ID:<guid>` | Segment id for the region with that GUID (braces stripped) |
| Event | `SPROUT_SEGMENT_LOOP:<guid>` | `0` or `1` for that region |
| Event/Group | `SPROUT_FX` | Canonical bank FX chain: `id\|type\|bypass\|k=v,...` per processor, separated by `;` |
| Group | `SPROUT_GROUP_ID` | Stable group id used by `layer.groupId` |
| Group | `SPROUT_GROUP_ID` | Stable generated id for a group folder, unique within the event |
| Event/Group | `SPROUT_FX` | Canonical bank FX chain: `id\|type\|bypass\|k=v,k=v` per processor, `;` between processors |
| Event/Group | `SPROUT_EXT_FX` | Custom extension FX: `id\|vendor\|provider\|bypass\|k=v,k=v` per processor, `;` between processors |
| Bank/Event/Group | `SPROUT_PARAMS` | Typed runtime parameters: `key=value` fields separated by `,`, records by `;` (PAR-1…PAR-11) |
| Layer | `SPROUT_LAYER_ID` | Stable generated id, unique within the event |
| Layer | `SPROUT_LAYER_SLUG` | Stable export slug, unique within the event |
| Event | `SPROUT_EVENT_COOLDOWN` | Retrigger cooldown in seconds (EVT-13) |
| Layer | `SPROUT_PLAYLIST_MODE` | `random`, `shuffle`, `round_robin` or `concurrent` |
| Layer | `SPROUT_PLAYLIST_AVOID_REPEAT` | `1` or `0` |
| Layer | `SPROUT_PLAYLIST_SELECTOR` | Trigger argument name that selects a variation group, e.g. `surface` |
| Layer | `SPROUT_PLAYLIST_DEFAULT_GROUP` | Group label used when the selector argument is omitted or unknown |
| Layer | `SPROUT_PLAYLIST_GROUPS` | Lane-to-group fallback map (`lane=group` separated by `;`) so replacing an item source keeps the lane's group |
| Layer | `SPROUT_PLAYLIST_GROUP_NAMES` | Declared variation-group labels (`;`-separated) for the Variation Pool group picker |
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
| Variation (item) | `SPROUT_VARIATION_WEIGHT` | Variation-pool weight, greater than zero |
| Variation (item) | `SPROUT_VARIATION_GROUP` | Optional variation-group label, e.g. `gravel` or `concrete` |

`SPROUT_PARAMS` records carry `id`, `name`, `min`, `max`, `default`, an optional `label`, and an
optional target: `scope` (`bank`, `event`, `layer`, `group` or `fx`), the owner ids for that scope,
and exactly one of `property` or `providerParam`. For example:

```text
id=par_drive,name=tape_drive,min=0,max=1,default=0.4,label=Tape Drive,scope=fx,groupId=master,fxId=fx_tape,providerParam=drive
```

Event and group records share event scope, so names and `(scope, owner, binding)` targets must be
unique across both. `validateParameterProviders()` checks a provider-FX or generator target against
the local provider catalog and reports unknown providers or undeclared provider parameters; the
authoring UI surfaces those diagnostics when it lands (T106).

**Terminology.** The schema and spec call event/group folder processors “bank FX” because they are
declared in the bank manifest. The UI calls those **Standard FX**; provider-backed effects are
**Provider FX** (schema `extensions.<vendor>.fx`). Both live on **event or group folders**. A bank
folder is only a container in v1: it can carry bank properties and runtime parameters, but not
Standard or Provider FX.

Values are validated on load and reported against the named track or region; nothing is repaired
silently. Invalid ids, an unknown event type, and duplicate bank/event ids are **errors** that block
export. A missing bank name falls back to the track name and a missing event type falls back to
`action`, each with an explicit warning. Segment metadata lives on the event track because REAPER
regions have no `P_EXT` state; region names and bounds are still read live from REAPER.

**Sprout: Bank properties...** edits the selected bank folder's name and its `reverbSend` value
(0..1). The value is stored as `SPROUT_PARAM_reverbSend` and exported as that bundle's bank
parameter, so two banks can ship different defaults. The bank name is also written back to the track
name for clarity; the stable `bankId` never changes.

**Sprout: Event/Group FX (standard)...** edits the canonical FX chain on an event or group folder.
It opens the web-based **Standard FX** page in the Sprout workspace: add/remove/edit/bypass
processors and edit their legal parameters in place. The native editor remains the fallback when the
webview is not available. Opening it on
empty chain goes straight to the native FX type menu. The chain manager is a native menu with
**Add standard FX**, **Edit processor**, **Remove processor**, **Move up/down**, **Clear chain** and
**Done**;
adding or editing prompts for the processor's legal parameters. The chain is stored as `SPROUT_FX`
and exported as `event.fx` or `groups[].fx`; it is skipped during the bounce. When a validation
target is selected, standard FX types the target does not declare are shown disabled as
`[not in target]`; the target can declare Unity's native filters just as easily as a provider.

The canonical chain is exported verbatim. The provider registry and its fidelity metadata are
retained for the Sprout Player plugin's eventual FX parity (T100); the REAPER extension itself does
not load or audition plugins (EXP-18, EXP-32, EXP-33). Unknown types are reported `unsupported` and
never guessed; arbitrary VST/CLAP plugins are never used.

**Sprout: Event/Group FX (provider)...** edits provider-backed custom FX on an event or group folder. Opening it
on an empty chain goes straight to the native provider menu. The chain manager is a native menu with
**Add provider**, **Edit processor**, **Expose parameter**, **Remove processor**, **Move up/down**,
**Clear chain** and **Done**. Adding seeds the chosen provider's declared parameters with manifest
defaults; **Expose parameter** opens a native parameter menu (with Search for long lists) and writes
a `SPROUT_PARAMS` record targeting the processor. The chain is stored as `SPROUT_EXT_FX`; only the
stable provider id and normalized public values are kept. Missing or platform-unavailable providers
are shown as badges, and a provider whose version/hash is not in the selected runtime profile is
shown disabled as `[not in target]`.

**Sprout: Runtime parameters...** manages `SPROUT_PARAMS` on a bank, event or group folder. It opens
the web-based **Runtime Parameters** page in the Sprout workspace: add/remove, double-click to edit,
target/binding pickers, standard-FX creation, event/group/layer gain-pan validation, and direct
`SPROUT_PARAMS` writes. The native manager remains the fallback when the webview is not available.
Opening
it on an empty scope goes straight to the Add wizard. The manager is a native menu that lists every
record with its target and provider badge, plus **Add parameter**, **Edit parameter**, **Remove
parameter** and **Done**. Adding is instance-first and uses native menus: choose an event, group,
layer, standard FX or provider FX, then a core property or a provider parameter (long parameter
lists get a Search entry). The wizard also offers **Add standard FX...** and **Add provider FX...**
so creating a runtime-controlled processor and exposing its first parameter happens in one flow;
the standalone FX editors are the advanced path. Names and targets are checked against the whole
event scope, so duplicates are blocked before writing. A bank FX with no parameter target warns at
export (EXP-38). When a runtime profile is selected, FX targets it does not support are left out of
the Add wizard and existing provider targets get a `[not in target]` badge. Provider manifests are
rescanned from `SPROUT_PROVIDER_PATH` and the per-user provider directory each time the manager or
provider FX editor opens.

**Sprout: Prepare stable IDs** also adopts hand-built projects: it assigns missing bank, event and
group ids, writes the bank name from the track name, and defaults a missing event type to `action`
(or `timeline` when a start segment is present). Run it once before rendering or exporting.

Ids and slugs are never derived from names once assigned. **Sprout: Prepare stable IDs** fills in any
missing event/layer/variation id and slug, plus a group id for each event's group folder, resolving
collisions with `-2`, `-3`, … within the bank, event or layer. A stored slug that is not a valid
kebab-case slug (for example an underscore) is repaired from the name, because it could never be
exported. Re-running it is safe: existing valid values are left untouched. Renaming a track or item
afterwards does not change its exported id or filename.

This is the manual acceptance step for T067/T068: create a bank and both event types, optionally
hand-edit a key to a bad value, then inspect the layout and confirm the console names the exact
problem. CI builds both targets and runs the metadata, layout, model, provider-catalog and
parameter-target tests.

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
<root>/<bank-slug>/requirements.json
```

Each WAV is 48 kHz, 24-bit PCM, written from the variation's active take and verified by re-reading
its header. A non-looping item stages the source up to the item length; a looping item repeats the
source to fill the item length. Identical sources within the bank are staged once and counted as
deduplicated. No tail padding or normalisation is applied.

**Layer-track and take FX are baked** with REAPER's stock **Apply track/take FX to items** action, in
one undo block that restores the item and selection. Item/take volume, pan and pitch are baked with
them, as are the item's fade-in and fade-out handles. They are fixed trims, not bank runtime
parameters. Only the layer track fader/pan become `layer.gainDb`/`layer.pan`; event and group faders
are also runtime gain. This excludes master FX and track sends.

**Group and event folder FX are declarative bank FX** (EXP-31): they are written to `bank.json` as
`groups[].fx` / `event.fx` and are **not** baked, so the bounce is dry and an effect is never applied
twice. The canonical chain is declared in `SPROUT_FX` on the event or group folder track as
`id|type|bypass|k=v,k=v` per processor, processors separated by `;` (for example
`fx_lp|lowpass|0|cutoffHz=800,q=0.707`). The REAPER plugin on the folder is only an authoring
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
The manifest now covers bank and event parameters (`property` or `providerParam` targets), groups
(`groups[]` plus `layer.groupId`) and scatter layers; a scatter layer's `duration` is the event span
(its segment range for a timeline, the content end for an action), matching the bank model. Event and
group FX are written as `event.fx` / `groups[].fx`, and custom extension FX under
`extensions.<vendor>.fx` (the FX inspector is T084b, the provider registry T084c and custom extension
FX T084d). Wiring the shared conformance validator into the gate is still pending T073. Unsupported
layouts block with a message rather than writing a partial bundle.

Each bundle also gets a sibling `requirements.json` listing the WAV codec, every standard FX type and
each provider id/version/hash the bank uses. Providers are resolved from the local registry at export
time; a missing package is recorded under `unresolvedProviders` and reported as a warning, but export
still succeeds. To gate an export against a runtime, an integrator or QA step can run
**Sprout: Runtime profile...** and choose a profile from the dropdown, or set
`SPROUT_RUNTIME_PROFILE=/path/to/manifest.json` (the older
`SPROUT_VALIDATION_TARGET` and `SPROUT_TARGET_CAPABILITIES` are still read). This is optional and
normally configured once for a project/runtime; a designer's everyday export does not need it.

Profiles live in the per-user Sprout folder:

```text
~/Library/Application Support/Sprout/runtime-profiles/*.json   # macOS
%APPDATA%\Sprout\runtime-profiles\*.json                       # Windows
$XDG_CONFIG_HOME/sprout/runtime-profiles/*.json                # Linux
```

The dropdown lists **None**, every profile in that folder and **Choose file...**; the selection is
remembered in `runtime-profile.txt` in the same folder. Older `validation-target.txt` and
`target-capabilities.txt` files are still read. A profile is just a capability manifest, so it can
be named anything; `sprout-target.json` is the conventional name if you later want a
project-local profile.

```json
{
  "schemaVersion": "1.0.0",
  "name": "Unity 1.2",
  "kind": "runtime",
  "codecs": ["wav", "ogg"],
  "standardFx": ["gain", "lowpass", "highpass", "compressor"],
  "providers": [
    {
      "id": "sprout.gain",
      "version": "1.0.0",
      "hash": "sha256:4142b2bdfe27f7c3d4d97342d50f5537bd8fc7d49a97025657691e42af5a796e"
    }
  ]
}
```

`kind` is `runtime` for a game/engine adapter or `preview` for a preview plugin. `standardFx` is the
vocabulary the runtime implements (Unity's native filters go here); `providers` lists native provider
packages by id, version and hash. The format is
[`schema/capabilities.schema.json`](../schema/capabilities.schema.json).

When a runtime profile is selected, a missing codec, standard FX type, provider, or a provider
version/hash mismatch blocks export with a message naming the missing capability. The same profile
also constrains authoring menus: unsupported standard FX and provider packages are shown disabled
rather than silently allowed. Standard FX are a vocabulary, not a specific implementation — a Unity
or Csound runtime declares its native filters in `standardFx`, while a provider package declares its
own effect. Without a profile, export and authoring remain engine-agnostic and never require the
preview plugin.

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

## Auditioning

The REAPER extension remains **authoring and export only**: it has no transport hooks, deck playback
or preview state. Use **Sprout: Inspect layout**, **Sprout: Prepare stable IDs**, **Sprout: Render
bank to staging** and **Sprout: Export banks...** to verify a project.

For real-time auditioning, select a track inside an event and run **Sprout: Preview in Sprout
Player**. The extension writes a single-event preview bank and an atomic
`preview-session.json`, then inserts or reuses **SproutPreview** on a dedicated **Sprout Player**
track and opens its window. The plugin watches the session file and reloads automatically, so the
current event auditions with no path entry. While the preview runs, the extension also mirrors the
event, group and layer track faders plus each playlist/scatter item's volume into
`preview-live.json` about ten times per second; the plugin applies those gain/pan changes in place,
so fader and item-trim moves are audible without reloading the bank.

The plugin currently reads the project media directly and supports WAV and Ogg Vorbis with
multi-layer mixing. It does not yet apply group/event FX or preserve the full group structure from
the authored project; that parity work is tracked as T096a/T100.

### Track context menu

Right-click a folder or layer track in the track control panel to edit it without JSON:

- **Sprout: Bank properties...** on bank folders.
- **Sprout: Event/Group FX (standard)...** and **Sprout: Event/Group FX (provider)...** on event and group folders.
- **Sprout: Runtime parameters...** on bank, event and group folders.
- **Sprout: Event properties...** — the action event's retrigger cooldown (EVT-13).
- **Sprout: Variation pool...** — selection mode (`random`, `shuffle`, `round_robin`,
  `concurrent`), avoid-repeat, per-variation weight and variation group, plus the layer's group
  selector name and default group. In the workspace Variation Pool page, label variants with groups
  such as `gravel` or `concrete`, set the selector to `surface`, and choose a default group so one
  event can serve several surfaces. Saving also writes a lane-to-group map on the track so replacing
  an item with a new file in REAPER does not lose that lane's group. The Sprout Player shows a
  selector dropdown and passes the chosen group to triggers.
- **Sprout: Scatter properties...** — spawn rate, rate jitter, max count/concurrent, pan spread,
  gain/pitch randomisation, cooldown and avoid-repeat.

The same editors are available under **Extensions > Sprout**. Runtime parameters, Event properties,
Variation pool, Scatter properties and Event/Group FX open in the workspace on supported hosts. The
native slider dialogs remain as a fallback: drag a trackbar or type an exact value in its number
field, then **Apply**. **Revert** restores the values from when the window opened; **Close** discards
changes. Values are validated before anything is written and changes go straight to `P_EXT`, ready
for the next export or Sprout Player preview.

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
- A **variation** or **scatter pool item** is an item on a fixed lane of a layer track. Item/take
  volume is a fixed trim baked into that variation's exported audio; the Variation pool and Scatter
  pages expose it for convenience. It is not a bank runtime parameter. Item fade-in/out handles are
  applied in preview and baked at export too. Muting an item keeps it in the pool and selection
  weights but renders it as silence; delete the item to remove it.
- Lanes are **alternatives** for a playlist and a **pool** for scatter; neither is simultaneous
  multi-stem content. A multi-stem bed is one child track per stem.

The inspector classifies a layer from its items and metadata:

- one item on an ordinary track → `audio`
- items in fixed lanes → `playlist`
- items in fixed lanes with `SPROUT_SCATTER_*` metadata → `scatter` pool
- several items on an ordinary track without scatter metadata → legacy `scatter` pool

Run **Sprout: Prepare stable IDs** once the tree is authored. It assigns ids and export slugs to
events, layers and variations and resolves collisions; afterwards, renaming a track or item leaves
the exported id and filename unchanged. **Sprout: Inspect layout** warns when a slug is missing,
invalid or duplicated, and when a layer has no audio or a lane has more than one item.

`test-project/sprout-timeline.rpp` is a four-stem timeline event built this way; open it and run
**Sprout: Inspect layout** to see four layers. `test-project/sprout-layout.rpp` shows the playlist
case, with three variations in fixed lanes on one layer. `test-project/sprout-segments.rpp` focuses
on a three-segment timeline graph with a loop and a gap; `test-project/sprout-segment-jump.rpp` maps
four 5 s pitch sections to jump-target segments.

## Layout

| Path | Purpose |
| :--- | :--- |
| `src/entry.cpp` | Entry point, action/menu registration, capability logging |
| `src/authoring.cpp` | Bank/event creation, segment assignment and stable id preparation |
| `src/ui.cpp` | Dock window and choc WebView host (WebView2/WKWebView) |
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
| `tests/provider_catalog_tests.cpp` | Provider manifest parsing, scanning and availability |
| `tests/parameters_targets_tests.cpp` | Instance-first target choices and provider badges |
| `cmake/FetchDependencies.cmake` | Pinned SDK/WDL fetches |
| `.github/workflows/native.yml` | macOS universal + Windows MSVC matrix |

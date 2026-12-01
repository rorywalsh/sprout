# Sprout REAPER extension

Native C++ front-end (plan.md §8.1). This scaffold registers a **Sprout browser** action, adds it to
the Extensions menu and opens a dockable window. Authoring, preview and export land in T066–T086.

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

CI skips this. To disable it locally, configure with
`-DSPROUT_REAPER_USER_PLUGINS=`; to target another REAPER install, pass that path.
A running REAPER on Windows can lock the DLL — the build warns and continues; close REAPER and
rebuild to update it.

The build downloads `reaper_plugin.h`, `reaper_plugin_functions.h` and a pinned WDL commit. Hashes
and the commit are in `cmake/FetchDependencies.cmake`; updating them is a reviewed change (T12).

## Load it in REAPER

Copy the artifact into the per-user plug-ins folder:

- macOS: `~/Library/Application Support/REAPER/UserPlugins/reaper_sprout.dylib`
- Windows: `%APPDATA%\REAPER\UserPlugins\reaper_sprout.dll`

Restart REAPER. On load the extension logs a capability line to the REAPER console, for example:

```
Sprout native scaffold (macOS, arm64): extensions menu available, dock window available.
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
    - event folder "Ambience" has no event id; inspect layout only
```

Structural detection works without metadata so you can inspect a hand-built project immediately.
Missing `SPROUT_BANK_ID`, `SPROUT_EVENT_ID` or type values are reported as warnings; T068 adds the
canonical keys.

This is the manual acceptance step for T066: the inspected tree must match the expected bank/event/
group/layer structure. CI builds both targets and runs the portable layout parser tests.

This is the manual acceptance step for T064: the extension loads and opens the dock on both
platforms. CI builds both targets and verifies the exported `ReaperPluginEntry` symbol.

## Layout

| Path | Purpose |
| :--- | :--- |
| `src/entry.cpp` | Entry point, action/menu registration, capability logging |
| `src/ui.cpp` | Placeholder dock window (SWELL on macOS, Win32 on Windows) |
| `src/capabilities.cpp` | Platform and architecture probes |
| `src/model/` | Portable bank model: loading, selection, scatter, transport, envelopes |
| `src/layout/` | Portable authoring-layout parser (banks, events, groups, layers, lanes) |
| `src/reaper_layout.cpp` | REAPER track snapshot adapter for the layout parser |
| `tests/model_tests.cpp` | Model checks against the conformance fixtures |
| `tests/layout_tests.cpp` | Layout checks for multi-bank, orphan, group and lane cases |
| `cmake/FetchDependencies.cmake` | Pinned SDK/WDL fetches |
| `.github/workflows/native.yml` | macOS universal + Windows MSVC matrix |

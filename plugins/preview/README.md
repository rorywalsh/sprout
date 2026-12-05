# Sprout Preview plugin

A real-time audition plugin for Sprout bundles, built on
[Lattice](https://github.com/rorywalsh/lattice). It is the host-side runtime that the
REAPER extension no longer tries to be.

This is the first spike. It loads a bundle, plays the first timeline event, loops
segments and performs sample-accurate crossfades between segments. The webview is
the UI; all audio is rendered natively by the plugin.

## Current scope

- CLAP, VST3 and AUv2 via Lattice/clap-wrapper.
- Loads a bundle directory or `bank.json` path.
- Supports one timeline event with one audio layer.
- WAV audio only (16/24/32-bit PCM or 32-bit float, mono/stereo).
- Segment loop and crossfade playback.
- Webview event list, segment jump buttons and a log.

Not yet: OGG/MP3 decoding, multiple layers/groups, playlists, scatter, parameters,
envelopes, host transport sync, ARA, and a native file picker.

## Build

Requirements: CMake 3.25+, C++20, Xcode/macOS or Visual Studio 2022/Windows, and
network access on the first configure. Lattice fetches CLAP, clap-wrapper,
clap-helpers, nlohmann/json and the other dependencies.

```sh
cmake -S plugins/preview -B build/preview-plugin \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/preview-plugin --config Release --target SproutPreview_clap
ctest --test-dir build/preview-plugin -C Release --output-on-failure
```

The first configure/build is slow because it fetches and builds the plugin
dependencies.

Outputs are under `build/preview-plugin/SproutPreview_assets/`:

- macOS: `SproutPreview.clap`, `SproutPreview.vst3`, `SproutPreview.component`
- Windows: the CLAP/VST3 bundles under `SproutPreview_assets`

Set `-DCOPY_AFTER_BUILD=ON` to copy the built formats into the per-user plug-in
folders.

## Try it

1. Build and install the CLAP plugin.
2. Insert **SproutPreview** on a track in REAPER or another CLAP host.
3. Open the plugin UI.
4. Enter the bundle path, for example:

   ```text
   /Users/you/sourcecode/sprout/conformance/fixtures/segment-jump
   ```

5. Press **Load**, then **Play**.
6. Press a segment button to jump with a two-second crossfade.

Alternatively set `SPROUT_PREVIEW_BUNDLE` in the host environment before launch
and the plugin loads it when the UI opens.

The plugin is currently an audio-effect-style plugin with stereo in/out. It ignores
its input and renders the bank on its output. If your host does not process it on an
empty track, put a silent item on the track or enable input monitoring.

## Layout

| Path | Purpose |
| :--- | :--- |
| `src/Engine.*` | Bank loading, WAV decode, segment transport and crossfade mixer |
| `src/Wav.*` | Minimal PCM/float WAV reader |
| `src/SproutPreviewProcessor.*` | Lattice processor, webview messages and state |
| `src/html/` | Webview UI |
| `tests/` | Headless runtime checks against the `segment-jump` fixture |

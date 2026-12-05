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
- Watches the Sprout preview session file and reloads automatically.
- Supports one event with multiple audio layers (stems are mixed together).
- WAV (16/24/32-bit PCM or 32-bit float) and Ogg Vorbis, mono/stereo.
- Applies layer and group gain, layer pan and source offset/playrate.
- Segment loop and crossfade playback; the session can select the start segment.
- Webview event list, segment jump buttons and a log.

Not yet: MP3 decoding, layer/group FX, playlists, scatter, parameters, envelopes,
host transport sync, ARA, and a native file picker.

Ogg Vorbis decoding uses the public-domain `stb_vorbis` library.

## REAPER handoff

REAPER is the authoring environment; the plugin is the audition runtime. In REAPER,
select an event or one of its tracks and run **Sprout: Preview in Sprout Player**
(track context menu or the Extensions menu). The extension:

1. Detects the bank/event under the selection.
2. Writes a single-event preview `bank.json` to
   `~/Library/Application Support/Sprout/preview-bank/bank.json` on macOS
   (`%APPDATA%\Sprout\preview-bank` on Windows, `~/.config/sprout/preview-bank`
   elsewhere). Audio paths point at the project media.
3. Writes `preview-session.json` next to it using a temp file plus rename.
4. Inserts `SproutPreview` on a **Sprout Preview** track, or reuses an existing
   instance, and opens its window.

The plugin polls the session file every 500 ms and reloads when its contents
change (a per-request id means previewing the same event again still restarts it).
No path entry, networking or project state injection is involved. The session
records the bank path, event id, start segment and whether playback should start
immediately. A session that already existed when the plugin instance was created
is loaded without auto-playing, so reopening a project does not surprise you with
audio.

For isolated testing, set `SPROUT_PREVIEW_SESSION` to override the session file
path in both the extension and the plugin.

The preview bank references the original media, so it normalises segment times to
the first audio file the runtime reads (including the item's source offset). Item
gain/pan, playrate and additional layers are not applied yet; those remain part of
the full runtime work.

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

1. Build and install the CLAP/VST3/AU plugins and the REAPER extension.
2. In REAPER, run **Sprout: Preview in Sprout Player**. The extension opens the
   plugin and loads the current event automatically.
3. In another CLAP/VST3/AU host, set `SPROUT_PREVIEW_BUNDLE` to a bundle
   directory or `bank.json` before launching the host, then insert
   **SproutPreview**. For example:

   ```sh
   SPROUT_PREVIEW_BUNDLE=/Users/you/sourcecode/sprout/conformance/fixtures/segment-jump \
     /path/to/YourHost.app/Contents/MacOS/YourHost
   ```

4. Press **Play**.
5. Press a segment button to jump with a two-second crossfade.

Alternatively set `SPROUT_PREVIEW_BUNDLE` in the host environment before launch
and the plugin loads it when the UI opens.

The plugin is currently an audio-effect-style plugin with stereo in/out. It ignores
its input and renders the bank on its output. If your host does not process it on an
empty track, put a silent item on the track or enable input monitoring.

## Layout

| Path | Purpose |
| :--- | :--- |
| `src/Engine.*` | Bank loading, segment transport and multi-layer crossfade mixer |
| `src/AudioFile.*` | WAV/Vorbis decoder dispatch |
| `src/Wav.*` | Minimal PCM/float WAV reader |
| `src/third_party/stb_vorbis.c` | Public-domain Ogg Vorbis decoder |
| `src/SproutPreviewProcessor.*` | Lattice processor, webview messages and state |
| `src/html/` | Webview UI |
| `tests/` | Headless runtime checks against the `segment-jump` fixture |

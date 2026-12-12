# Sprout Player plugin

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
- Applies layer and group gain/pan, layer source offset/playrate and grouped buses.
- Runs standard FX chains (gain, filters, compressor, delay) on event and group buses.
- Hosts registered native effect providers from the local provider registry.
- Runtime parameter sliders for FX targets and event/group/layer gain and pan,
  bound to the preview bank's `parameters`.
- Double-click a parameter in the REAPER workspace to edit it.
- Segment loop and crossfade playback; the session can select the start segment.
- Closing the editor stops audition playback (unlike a normal insert effect).
- Variation pools: one variation per trigger (`random`, `shuffle`, `round_robin`)
  or all at once (`concurrent`), with weights and avoid-repeat.
- Scatter layers: deterministic spawn scheduling across the layer span with rate
  jitter, max count/concurrency, pan spread, gain/pitch randomisation, cooldown
  and avoid-repeat; the schedule is regenerated on each loop pass.
- Event retrigger cooldown: triggers inside the window are ignored and shown as locked.
- The UI shows which variation each pool selected while auditioning.
- Webview event list, segment jump buttons, parameter sliders and a log.
- Provider registry: scans local packages at instantiation, verifies hashes,
  lazily loads referenced libraries and probes the native ABI.

Not yet: MP3 decoding, generator playback, timeline
envelopes, parameter targets on layers/events/groups, host automation, host
transport sync, ARA, and a native file picker.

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
4. Inserts `SproutPreview` on a **Sprout Player** track, or reuses an existing
   instance, and opens its window.

The plugin polls the session file every 100 ms and reloads when its contents
change (a per-request id means previewing the same event again still restarts it).
A second file, `preview-live.json`, mirrors the event/group/layer track faders and the
pool-item volumes from REAPER about ten times per second while a preview is active.
The plugin applies those gain and pan values in place, without reloading audio or
restarting playback, so you can audition a fader or item-volume move while the
Sprout Player is running. Item volume is still a fixed trim at export; the live
mirror is preview-only.
No path entry, networking or project state injection is involved. The session
records the bank path, event id, start segment and whether playback should start
immediately. A session that already existed when the plugin instance was created
is loaded without auto-playing, so reopening a project does not surprise you with
audio.

For isolated testing, set `SPROUT_PREVIEW_SESSION` to override the session file
path in both the extension and the plugin, or `SPROUT_PREVIEW_LIVE` to override
just the live-mix file.

The preview bank references the original media, so it normalises segment times to
the first audio file the runtime reads. Item gain and item fade-in/out are applied
so audition matches the bounce; item pan and playrate are not applied yet.

## Providers

Native effect and source packages are read from an explicit local registry; the
bank only carries stable provider ids and public parameter values. At plugin
instantiation the registry scans:

1. each directory in `SPROUT_PROVIDER_PATH` (path-separated with `:` on macOS
   and Linux, `;` on Windows);
2. the per-user directory: `~/Library/Application Support/Sprout/providers` on
   macOS, `%APPDATA%\Sprout\providers` on Windows, and
   `$XDG_DATA_HOME/sprout/providers` (or `~/.local/share/sprout/providers`) on
   Linux.

Each package directory contains a `provider.json` and the binaries it declares.
Scanning reads manifests and verifies the current platform binary's SHA-256; it
never executes provider code. Only providers referenced by a loaded bank are
lazily opened, then the ABI is probed before use. Missing, unsupported,
hash-mismatched and version-mismatched providers are reported in the status
payload (`providerIssues`) and never crash audio.

There is no hot reload in v1: add a package, then reinstantiate the plugin (or
reopen the host project) to pick it up. `ProviderRegistry::rescan()` exists for
UI-only callers and drops cached library handles. Provider directories and
manifests are documented in [`sdk/README.md`](../sdk/README.md) and
[`docs/implementer-guide.md`](../docs/implementer-guide.md).

## Build

Requirements: CMake 3.25+, C++20, Xcode/macOS or Visual Studio 2022/Windows, and
network access on the first configure. Lattice fetches CLAP, clap-wrapper,
clap-helpers, nlohmann/json and the other dependencies.

```sh
cmake -S preview -B build/preview-plugin \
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
| `src/Wav.*` | Minimal PCM/float WAV reader, including `WAVE_FORMAT_EXTENSIBLE` (the form REAPER and ffmpeg write for 24-bit audio) |
| `src/provider/ProviderRegistry.*` | Manifest scan, hash/ABI checks and lazy loading |
| `src/provider/Sha256.*` | SHA-256 for provider content hashes |
| `src/provider/SharedLibrary.*` | Platform dynamic-library wrapper |
| `src/third_party/stb_vorbis.c` | Public-domain Ogg Vorbis decoder |
| `src/SproutPreviewProcessor.*` | Lattice processor, webview messages and state |
| `../ui/player.html` | Webview UI; `ui/sprout.css`, `ui/host.js` and `ui/components.js` are inlined at build time |
| `tests/` | Headless runtime checks and provider registry tests |

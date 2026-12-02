# Sprout test projects

Five hand-built REAPER projects for the authoring-layout inspector. Open one and run
**Extensions → Sprout: Inspect layout**; the console should report the tree below.

## `sprout-layout.rpp` — variations in lanes

A playlist layer with three fixed lanes:

```
Core                         bank folder
  Footstep                   event folder (action)
    lyr_footsteps            layer track with three fixed lanes
      lane 1: variation_18
      lane 2: variation_28
      lane 3: variation_38
```

The three footsteps are **variations in one playlist layer**, one item per fixed lane, so the
inspector reports one bank, one event and one layer with `playlist, 3 variation(s)`.

This project starts **without Sprout metadata** to exercise adoption. Run **Sprout: Prepare stable
IDs** (or **Render bank to staging**, which prepares first) to assign bank/event/layer/variation IDs
and slugs.

The layer also carries playlist settings in `P_EXT`:

```
SPROUT_PLAYLIST_MODE random
SPROUT_PLAYLIST_COOLDOWN 1.0
SPROUT_PLAYLIST_AVOID_REPEAT 1
```

Previewing the event loops the footstep span and switches the active lane each pass; the console logs
the chosen variation per pass. The one-second cooldown prevents the same variation from repeating
immediately.

## `sprout-timeline.rpp` — a four-stem music bed

```
Bank 1                       bank folder
  Timeline 1                 event folder (timeline)
    Stem 1                   layer track, gloomy stem 1
    Stem 2                   layer track, gloomy stem 2
    Stem 3                   layer track, gloomy stem 3
    Stem 4                   layer track, gloomy stem 4
```

Each stem is a **layer track**, so every stem has its own fader, pan and FX chain. That is the
authoring shape for `layer.gainDb` / `layer.pan` (LAY-4); per-item volume on a variation's item is
the variation's own `gainDb`. The event folder fader sets event-level gain.

Two project regions map to timeline segments:

```
Intro   0.0 - 16.0   loop off   (start segment)
Bed    16.0 - 40.0   loop on
```

Region GUIDs are keyed on the event track through `SPROUT_SEGMENT_ID:<guid>` and
`SPROUT_SEGMENT_LOOP:<guid>`, with `SPROUT_START_SEGMENT` naming the entry point. Region names and
bounds stay in REAPER, so dragging a region updates the segment without touching metadata.

The inspector classifies each layer from its items (`audio`, `playlist`, `scatter` or `empty`) and
prints layer and variation ids/slugs. The samples were authored by hand, so run **Sprout: Prepare
stable IDs** once in REAPER to assign them; after that, renaming a track or item leaves the exported
filename unchanged.

**Lanes are not layers.** Fixed lanes on one track are playlist variations — alternatives where one
plays at a time — not simultaneous stems. A multi-stem bed belongs on child layer tracks, as above.

The inspector should report one bank, one timeline event with two segments and four layers, each
with `items, 1 item(s)` and no playlist lanes.

## `sprout-segments.rpp` — a segment graph

A compact timeline event for testing region→segment mapping:

```
Segments Bank                bank folder
  Adaptive Music             event folder (timeline)
    Pad                      layer track (-1 dB, item loops)
    Pulse                    layer track (item loops)
```

Three regions form the graph, with a legal gap between Intro and Bed and a plain marker that is
**not** a segment:

```
Intro    0.0 -  8.0   loop off   (start segment)
        8.0 - 10.0   gap
Bed     10.0 - 18.0   loop on
Outro   18.0 - 24.0   loop off
Cue      8.0           marker, ignored
```

The inspector should report three segments in start order, `start segment: seg_intro`, `Bed` marked
`loop`, and no warnings. The gap is allowed by SEG-2; the marker proves only regions become
segments.

## `sprout-playlist.rpp` — a fully labelled playlist

```
Playlist Bank              bank folder
  Footstep                 action event
    Footsteps              playlist layer, three fixed lanes
      soft                 weight 2
      medium               weight 1, cooldown 1.5 s
      hard                 weight 1
```

All bank/event/layer/variation identity and playlist settings are stored in `P_EXT`. The layer uses
`shuffle`, cooldown `1.0`, retrigger gap `1.0`, avoid-repeat `1`; `medium` has its own `1.5 s`
cooldown and `soft` has double weight. Previewing the event loops its content span and logs the
chosen variation with its pass time. With the 0.8 s loop and a 1.0 s retrigger gap, the preview plays
on one pass and is silent on the next:

```
Sprout: preview pass 1 at 0.00 s, layer "Footsteps" -> soft
Sprout: preview pass 2 at 0.80 s, layer "Footsteps" -> silence (retrigger gap 1.00 s)
Sprout: preview pass 3 at 1.60 s, layer "Footsteps" -> hard
```

The retrigger gap is the delay between any two plays. Cooldown is separate: it prevents the same
variation from returning too soon while other variations can still fill an allowed pass. With the
0.8 s loop, the 1.0 s layer cooldown prevents a variation from returning on the next allowed pass,
and `medium` stays out for longer because of its 1.5 s override. If every candidate is cooling, the
log shows `(cooldown override: all candidates cooling)` rather than silently ignoring the cooldown.

Because the sample is in `shuffle`, every variation is dealt once per cycle, so the cooldown may not
change the order until the cycle wraps. The retrigger gap is easier to hear because it silences whole
passes; set it to `0` to hear every pass.

This is the best project for checking weights/cooldown/retrigger selection and for exporting a
complete playlist manifest. Right-click the `Footsteps` track and choose **Sprout: Playlist
properties...** to open the slider window: change the mode (for example `round_robin`), drag the
layer cooldown or retrigger gap, then pick `soft`, `medium` or `hard` in the variation selector to
adjust its weight and cooldown. Leave **Use layer cooldown** checked on `soft`/`hard`; uncheck it on
`medium` to keep its own `1.5 s` cooldown. If preview is running it restarts with the new settings.

## `sprout-scatter.rpp` — a scatter layer

```
Scatter Bank              bank folder
  Ambience                event folder (timeline)
    Drips                 scatter layer
```

`Drips` has three pool items and scatter settings in `P_EXT`:

```
SPROUT_SCATTER_RATE 4
SPROUT_SCATTER_RATE_RANDOM 0.25
SPROUT_SCATTER_MAX_CONCURRENT 6
SPROUT_SCATTER_PAN_SPREAD 0.5
SPROUT_SCATTER_GAIN_RANDOM_DB 3
SPROUT_SCATTER_PITCH_RANDOM 0.2
SPROUT_SCATTER_AVOID_REPEAT 1
```

Previewing `Ambience` loops `Loop` (0–8 s), mutes the authored pool items and places temporary spawn
items per pass. The console logs each spawn with time, item, pan, gain and pitch. Change the seed or
spawn rate with **Sprout: Preview scatter settings...**; rate 0 realises nothing and the layer is
silent. Stopping preview removes every realised item and restores the pool mutes.

Right-click `Drips` and choose **Sprout: Scatter properties...** to open the slider window and edit
the spawn rate, jitter, counts, pan/gain/pitch randomisation and cooldown in place. Drag a slider or
type an exact value in its number field, then click **Apply**. The dialog works whether or not
preview is running; an active preview restarts so the change is heard immediately.

## Media

All projects reference media already committed under `conformance/fixtures/` with relative paths,
so no audio is duplicated here:

- Footsteps: `action-footsteps/audio/footsteps/` (CC BY 4.0 — see its `ATTRIBUTION.md`).
- Stems: `music-stems/audio/` (CC0 1.0 — see its `ATTRIBUTION.md`).

REAPER's `SOURCE VORBIS` chunks are used, so the projects stay small.

# Sprout test projects

Six hand-built REAPER projects for the authoring-layout inspector. Open one and run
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

The playlist mode, cooldown and avoid-repeat flag are authoring metadata exported to `bank.json`; a
future Sprout Preview plugin will use the shared selection model to choose a variation per pass.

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

## `sprout-segment-jump.rpp` — four pitch segments

A continuous four-pitch timeline event used as test material for the portable preview core and the
future Sprout Preview plugin:

```
Segment Jump Bank            bank folder
  Pitch Segments             event folder (timeline)
    Pitches                  layer track, 20 s continuous pitch bed
```

The layer is one 20 s item; four 5 s regions divide it into pitches:

| Segment | Bounds | Pitch |
| :--- | :--- | :--- |
| `seg_a` | 0.0–5.0 | 220 Hz (A3) |
| `seg_b` | 5.0–10.0 | 330 Hz (E4) |
| `seg_c` | 10.0–15.0 | 440 Hz (A4) |
| `seg_d` | 15.0–20.0 | 660 Hz (E5) |

The audio is a single synthesised 24-bit WAV at
`conformance/fixtures/segment-jump/audio/pitches.wav`; there is no silence between sections, and each
5 s section is phase-aligned for click-free looping. The event declares
`SPROUT_EVENT_DEFAULT_CROSSFADE 2`. All bank/event/layer/variation ids and slugs are already present;
no **Prepare stable IDs** run is needed.

The REAPER extension does not preview this project. It is intended for exercising the portable
preview/crossfade core today and the future plugin, which will consume the same bank and source
audio. The inspector should report one bank, one timeline event with four segments in start order,
one `audio` layer, and no warnings. The start segment is `seg_a`.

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
`shuffle`, cooldown `1.0`, avoid-repeat `1`; `medium` has its own `1.5 s` cooldown and `soft` has
double weight. These values are exported with the playlist and will drive the runtime's
weighted/cooldown choice. A future Sprout Preview plugin will expose the same selection state during
auditioning; the REAPER extension only edits the metadata.

The playlist settings are authoring metadata: they are exported in the bundle for the game runtime
and will be used by the future Sprout Preview plugin. Right-click the `Footsteps` track and choose
**Sprout: Playlist properties...** to change the mode (for example `round_robin`), layer cooldown and
per-variation weight/cooldown. Changes are written to `P_EXT`.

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

The scatter settings are authoring metadata exported in the bundle. Right-click `Drips` and choose
**Sprout: Scatter properties...** to edit the spawn rate, jitter, counts, pan/gain/pitch
randomisation and cooldown. Drag a slider or type an exact value, then click **Apply**; changes go
straight to `P_EXT`. The future Sprout Preview plugin will realise the shared spawn schedule from
the same model and seed.

## Media

All projects reference media already committed under `conformance/fixtures/` with relative paths,
so no audio is duplicated here:

- Footsteps: `action-footsteps/audio/footsteps/` (CC BY 4.0 — see its `ATTRIBUTION.md`).
- Stems: `music-stems/audio/` (CC0 1.0 — see its `ATTRIBUTION.md`).
- Pitch bed: `segment-jump/audio/` (synthesised, covered by the repository licence).

REAPER's `SOURCE VORBIS` chunks are used, so the projects stay small.

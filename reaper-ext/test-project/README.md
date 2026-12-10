# Sprout test projects

Seven hand-built REAPER projects for the authoring-layout inspector. Open one and run
**Extensions → Sprout: Inspect layout**; the console should report the tree below.

## `sprout-all.rpp` — all test banks in one session

A merged session for trying navigation with several banks and events in one project. It contains every
track and region from the other six projects, in this order:

```
Core / Footstep (playlist)
Playlist Bank / Footstep (playlist)
Scatter Bank / Scatter Traffic (timeline)
Segment Jump Bank / Pitch Segments (timeline)
Segments Bank / Adaptive Music (timeline)
Bank 1 / Timeline 1 (timeline)
```

Track and region GUIDs are preserved, media paths stay relative, and marker/region IDs are
renumbered so the sessions do not collide. `Core` is pre-adopted with stable bank/event/layer/item
IDs, so the whole session previews and exports without a **Prepare stable IDs** run. The point of
this project is to feel how the workspace and event navigation should behave when the session
contains many events.

`Scatter Traffic` previews in the Sprout Player: the pool items spawn across the looping 0–30 s region
at the track's scatter rate and overlap. The four CC0 traffic pool items are stacked on four fixed
lanes at the event start; the lane layout is only visual and does not affect scatter scheduling.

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
SPROUT_PLAYLIST_AVOID_REPEAT 1
```

The variation-pool mode and avoid-repeat flag are authoring metadata exported to `bank.json`; the
Sprout Player uses the shared selection model to choose a variation per trigger.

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
future Sprout Player plugin:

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
      medium               weight 1
      hard                 weight 1
```

All bank/event/layer/variation identity and variation-pool settings are stored in `P_EXT`. The layer
uses `shuffle` with avoid-repeat `1`, and `soft` has double weight. These values are exported with the
pool and drive the runtime's weighted choice. The Sprout Player exposes the same selection state
during auditioning; the REAPER extension only edits the metadata.

The variation-pool settings are authoring metadata: they are exported in the bundle for the game
runtime and used by the Sprout Player. Right-click the `Footsteps` track and choose
**Sprout: Variation pool...** to change the mode (for example `round_robin`) and per-variation weight.
Use **Sprout: Event properties...** to set the event's retrigger cooldown. Changes are written to
`P_EXT`.

## `sprout-scatter.rpp` — a scatter layer

```
Scatter Bank              bank folder
  Scatter Traffic           event folder (timeline)
    Traffic                 scatter layer, four fixed lanes
    Street Bed              looping audio bed layer
```

The `Street Bed` layer is a single 30 s seamless ambience loop. It is not part of the scatter
selection: its job is to guarantee that the event is never silent while the scatter layer adds
one-shots and extra movement on top — the usual FMOD pattern of a bed plus a scatterer.

`Traffic` has four CC0 traffic pool items, one per lane, and scatter settings in `P_EXT`:

- `traffic-street-ambience-1.wav` (30.00 s)
- `traffic-car-pass-1.wav` (2.60 s)
- `traffic-car-pass-2.wav` (3.30 s)
- `traffic-street-ambience-2.wav` (30.00 s)

```
SPROUT_SCATTER_RATE 4
SPROUT_SCATTER_RATE_RANDOM 0.25
SPROUT_SCATTER_MAX_CONCURRENT 6
SPROUT_SCATTER_MAX_COUNT 0
SPROUT_SCATTER_PAN_SPREAD 0.5
SPROUT_SCATTER_GAIN_RANDOM_DB 3
SPROUT_SCATTER_PITCH_RANDOM 0.2
SPROUT_SCATTER_COOLDOWN 0
SPROUT_SCATTER_AVOID_REPEAT 1
```

The scatter settings are authoring metadata exported in the bundle. Select `Traffic` and open
**Sprout workspace → Edit → Scatter properties...** to edit spawn rate, jitter, counts,
pan/gain/pitch randomisation and cooldown. Changes go straight to `P_EXT`. The Sprout Player
realises the shared spawn schedule from the same model and seed; the lane layout is only visual and
does not define spawn order.

Traffic audio: **PostProdDog — “Traffic and Car Doors on Busy Wet Street”**, Freesound pack
[28230](https://freesound.org/people/PostProdDog/packs/28230/), released under **CC0 1.0**. The
sounds were trimmed, normalised and faded for the scatter pool.

## Media

Most projects reference media already committed under `conformance/fixtures/` with relative paths.
The scatter projects use the traffic WAVs committed under `Media/`:

- Footsteps: `action-footsteps/audio/footsteps/` (CC BY 4.0 — see its `ATTRIBUTION.md`).
- Stems: `music-stems/audio/` (CC0 1.0 — see its `ATTRIBUTION.md`).
- Pitch bed: `segment-jump/audio/` (synthesised, covered by the repository licence).
- Traffic one-shots: `Media/traffic-*.wav` (CC0 1.0 — see `Media/ATTRIBUTION.md`).

REAPER's `SOURCE VORBIS` chunks are used for the conformance media and `SOURCE WAVE` for the traffic
WAVs.

# Sprout test projects

Two hand-built REAPER projects for the authoring-layout inspector. Open one and run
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
inspector reports one bank, one event and one layer with `playlist, 3 lane(s)`.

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

**Lanes are not layers.** Fixed lanes on one track are playlist variations — alternatives where one
plays at a time — not simultaneous stems. A multi-stem bed belongs on child layer tracks, as above.

The inspector should report one bank, one timeline event and four layers, each with `items, 1
item(s)` and no playlist lanes.

## Media

Both projects reference media already committed under `conformance/fixtures/` with relative paths,
so no audio is duplicated here:

- Footsteps: `action-footsteps/audio/footsteps/` (CC BY 4.0 — see its `ATTRIBUTION.md`).
- Stems: `music-stems/audio/` (CC0 1.0 — see its `ATTRIBUTION.md`).

REAPER's `SOURCE VORBIS` chunks are used, so the projects stay small.

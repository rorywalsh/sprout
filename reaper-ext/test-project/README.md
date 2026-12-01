# Sprout layout test project

Open `sprout-layout.rpp` in REAPER to test the authoring-layout inspector:

```
Core                         bank folder
  Footstep                   event folder (action)
    lyr_footsteps            layer track with three fixed lanes
      lane 1: variation_18
      lane 2: variation_28
      lane 3: variation_38
```

The three footsteps are **variations in one playlist layer**, one item per fixed lane. Run
**Extensions → Sprout: Inspect layout**; it should report one bank, one event and one layer with
`playlist, 3 lane(s)`.

The items reference the Ogg Vorbis footstep recordings already committed under
`conformance/fixtures/action-footsteps/audio/footsteps/` (CC BY 4.0 — see its `ATTRIBUTION.md`).
REAPER's `SOURCE VORBIS` chunk is used, so the project adds no duplicate media to the repository.

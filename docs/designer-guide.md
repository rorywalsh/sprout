# Sprout — Designer Guide

Audience: sound designers. No code, no JSON required.

This guide explains the Sprout concepts you author in REAPER and how they become a playable **bank**.
If you are integrating the bank into a game, give [`implementer-guide.md`](./implementer-guide.md) to
your programmer.

## What a bank is

A **bank** is a folder that holds one `bank.json` and the audio it uses. It is the unit you export and
ship. One REAPER project can contain several banks; every event belongs to exactly one bank.

Inside a bank there are **events**. An event is something the game asks for by id: a footstep,
a weapon, a piece of ambience. Each event has **layers**, and each layer plays either one file, a set
of variations, or a scatter pool.

A bank is a blueprint, not a player. The game engine loads it and decides when to trigger events,
set parameters and jump between segments.

## The two event types

| Type | Use it for | What happens |
| :--- | :--- | :--- |
| **Action** | Footsteps, impacts, UI, one-shots | One trigger starts one event instance. Layers start once. |
| **Timeline** | Music, ambience, beds | The event has segments and a playhead. It advances, loops or jumps until it ends. |

Choose action when the sound is a moment; choose timeline when the sound has structure over time.

Action events can also set a **retrigger cooldown**. After a trigger starts, further triggers are
ignored until the cooldown elapses. It never delays or queues a trigger; the event simply refuses to
start again yet.

## Layers, variations and scatter

Every layer is exactly one of these:

- **Single file** — always the same audio.
- **Variation pool** — a pool of variations. Each trigger chooses according to the pool’s selection mode:
  - *shuffle* deals every variation once before repeating, and never repeats across a reshuffle;
  - *random* picks weighted by each variation's weight;
  - *round robin* cycles in the order you arranged them;
  - *concurrent* starts every variation together (use for stacked stems that must align).
- **Scatter** — a pool that keeps spawning while the playhead is inside the layer. Use it for rain,
  gravel, chatter and other generative beds.

Variation pool options:

- **Weight** makes a variation more or less likely; weights are relative inside the layer.
- **Gain** is the variation's own level. Set item/take volume in REAPER, or use the Gain field in the
  Variation pool page. It is baked into the exported variation; only layer, group and event gain are
  runtime bank parameters.
- **Avoid immediate repeat** keeps the same variation from following itself.
- **Variation groups** — label variations with a group (for example `gravel`, `concrete`, `wood`),
  give the layer a selector name (for example `surface`) and optionally a default group. A trigger
  then passes `surface = concrete`; the runtime picks only from the concrete variations. Each group
  keeps its own shuffle, round-robin and avoid-repeat state. Omitting the selector or passing an
  unknown group falls back to the default group, then to ungrouped variations, and logs a
  `PLA_GROUP_FALLBACK` diagnostic for an unknown value. In the Variation Pool page, declare each
  group once at the top and assign it to variations with the Group dropdown. This keeps all
  footstep variations in one event instead of creating a separate event per surface.

Muting an item is not the same as removing it: a muted item stays in the pool and selection but
plays silence. Delete the item to take it out of the pool.

Scatter options:

Scatter is a spawner, not a sequence: each spawn is independent and can overlap the previous one.
The pool items' positions on the REAPER timeline are only an authoring layout; they do not set the
spawn order.

- **Spawn rate** is spawns per second; **rate random** adds jitter.
- **Max concurrent** caps overlapping spawns. Extra spawns are skipped and logged.
- **Pool item gain** is a fixed trim baked into that item's audio at export. It sits under the
  runtime layer gain and the random per-spawn gain. Use the Scatter page or item/take volume.
- **Item fade-in/out handles** are applied in the Sprout Player and baked into the exported WAV. Use
  them for a fixed fade on a variation or pool item.
- **Pan spread**, **gain random** and **pitch random** give each spawn variation; pan is a stereo hint,
  gain only attenuates, pitch is symmetric.
- A parameter can drive spawn rate while the game runs; zero means silence, and re-enabling does not
  fire a burst of missed spawns.

## Segments, transitions and loops

Timeline events are split into **segments** — named ranges such as Intro, Bed or Storm. You choose a
**start segment**; the host decides when to move.

- Moving **linearly** from one segment to the next is seamless: no new voice, no fade.
- **Jumping** restarts the destination at its segment start and crossfades from the current voice.
  The crossfade comes from the event default or from the jump override. A zero-length crossfade is a
  hard switch, still shaped by the short edge fade so it cannot click.
- A **looping** segment returns to its start with no fade. Looping material must be authored so the
  seam is clean.
- Jumping to a segment you are already in restarts it.
- Jumping to a segment id that does not exist changes nothing and reports a diagnostic.

Each timeline instance keeps its own playhead and parameter values. Game parameters and
variation-pool state are shared, so variation avoidance still makes sense across one-shots.

## Groups and effects

Use **groups** to route several layers through one bus and one FX chain. Layers without a group go to
the event master chain.

**Where you put an effect decides who applies it.** Layer-track, item and take FX are baked into the
exported audio. Group-folder FX become bank group FX, and event-folder FX become bank master FX; those
are written to the bank and skipped during the bounce, so the game engine applies them. Put an effect
on the layer/take when it is part of the recorded sound; put it on the group/event folder when the
engine should apply it **and you need to control it at runtime**.

A simple rule keeps authoring clear:

- **Fixed effect → normal REAPER FX.** Put it on the layer, item or take; it is baked. A fixed linear
  filter on each layer sounds the same as filtering the summed layers, so this covers most fixed EQ.
- **Runtime-controlled effect → Sprout Standard FX or Provider FX.** These exist so the game can
  change a parameter while the sound plays. Expose at least one parameter for every Sprout FX; an FX
  with no exposed parameter is a warning at export because it is invisible and better baked.

Fixed bus dynamics that must run after summing (for example a group compressor) are the exception,
and so is a bus effect that must follow layers with their own runtime parameters: those are explicit
engine FX, not the default result of adding a processor.

Supported v1 **standard FX** are gain, lowpass, highpass, bandpass, peaking, lowshelf, highshelf,
compressor and delay. They are an optional profile: a game engine may implement none, some or all,
and the preview reports anything it cannot reproduce. Effects are processed in the order you arrange
them. A processor can be bypassed without deleting its settings.

Add them through **Sprout: Runtime parameters... → Add parameter**: choose a standard FX type, set
its parameters, then choose the property to expose. You can also add a processor from the advanced
**Sprout: Event/Group FX (standard)...** editor, but that FX will warn at export unless a runtime
parameter targets it. Custom engine FX must be registered with the project/provider list; arbitrary
VST or CLAP plugins are not used as bank FX.

The standard processor list is exported with the bank. The **Sprout Player plugin** hosts standard FX
and registered provider effects from a versioned, hash-pinned registry and reports exact, approximate
or unsupported fidelity. The REAPER extension itself does not load or audition plugins.

**Parameter sliders** let the game drive a property while the sound plays. A parameter targets one
scope — bank, event, layer, group or effect — and exactly one binding: a core property (for example
layer gain, event pan, FX cutoff or scatter spawn rate) or a provider-owned parameter. Core properties
use the units and ranges in the generated [property reference](./property-reference.md); provider
parameters are normalized 0–1. The parameter itself stores only a name, `min`, `max` and a default —
there is no separate unit field.

Parameters can also carry an **envelope** that automates the target over time:

- *timeline seconds* — automate over the event's elapsed time, continuing across loops and jumps;
- *timeline normalised* — automate over 0…1 progress through the timeline.

Outside its points an envelope holds its first or last value. Envelopes never rewind when a segment
loops, so evolving beds keep evolving. Parameter-domain envelopes are not part of v1; a provider
parameter already has its own 0–1 interpretation.

## Auditioning

The REAPER extension is for authoring and export; playback belongs to the separate **Sprout
Preview plugin**. It does not drive REAPER's transport or use a deck. Use **Sprout: Inspect layout**
and **Prepare stable IDs** while authoring, then **Export banks...** to publish a bundle.

To audition the current event, select a track inside it and run **Sprout: Preview in Sprout
Player**. The extension writes a preview session, opens the plugin on a dedicated **Sprout Player**
track and starts playback automatically. The plugin supports WAV and Ogg Vorbis timeline and action
events, multi-layer mixing, variation pools, grouped FX, runtime parameters and event retrigger
cooldowns. Scatter and action-only generator sources are still being completed. A generator source
previews only when its provider package is installed; if it is missing, the plugin reports it
unsupported instead of launching the game engine. The preview
plugin is optional — export never requires it. The Web Audio player (`pnpm demo`) remains the
reference runtime and can be used to check an exported bundle against it.

## Exporting

Export publishes one or more banks to a destination folder.

1. Choose the destination root and the banks to publish (all or a subset). Banks you leave out keep
   their previous bundle on disk, byte for byte.
2. Choose the audio format — WAV is the default; compressed audio is optional.
3. Sprout renders each bank with fixed settings, bakes REAPER FX, references only that bank's audio and
   verifies headers.
4. Every staged bank is validated. If any bank has an error, the whole set is blocked and the previous
   bundles stay untouched.
5. Existing files are only replaced after you explicitly confirm; unrelated files are never deleted.
6. An export report lists the tool version, counts, warnings, voice budget, sizes, within-bank
   duplicate savings and the cross-bank duplication cost. Each bundle carries its own copy of shared
   audio, so cross-bank duplication is expected — the report names it so it is not a surprise.

The exported folder plus its audio is the bank your game loads.

## What you cannot do in v1

- No 3D positions, emitters or listener data in the bank. A game may spatialise each scatter spawn on
  its own; pan spread is only a stereo hint.
- No streaming; banks are loaded as assets.
- No zip packaging or Live Update between REAPER and a running game.
- No automatic transitions, conditions or priorities between segments; the game decides jumps.
- No per-segment envelope reset; timeline envelopes use monotonic elapsed time.
- No parameter-domain envelopes or parameter units; parameters use `min`/`max`/default and either a core property binding or a provider parameter.
- No generator seeking, looping or offline baking in v1; generator sources are action-only and one-shot.
- No implicit layer looping: shorten a layer with a duration or provide looped audio for segments.
- No hidden trigger debounce: an action event's retrigger cooldown is explicit, and the game may
  still decide not to call `play()`. The cooldown rejects a trigger; it never delays or queues one.

## Field cheat sheet

| Concept | What to set | Notes |
| :--- | :--- | :--- |
| Bank | ID, name, optional reverb send | IDs are stable across renames and exports |
| Event | ID, name, type, cooldown | Action or timeline; action events can set a retrigger cooldown |
| Layer | ID, mode | Exactly one of file, variation pool (`playlist`), scatter, generator |
| Layer timing | start time, duration | Absolute on the event timeline; duration truncates |
| Variation pool | mode, weights | Weights must be positive |
| Scatter | rate, jitter, concurrency, spread | Needs a finite layer duration |
| Generator | provider, public params | Action events only in v1; provider must be installed |
| Segment | ID, name, start, end, loop | Half-open spans; gaps are allowed |
| Group | ID, name, FX chain | Optional routing bus |
| Parameter | name, min/max/default, one binding | Core property or provider parameter; one parameter per binding |
| Extension | vendor block | Ignored by the core format |

Parameter scopes and core property units/ranges are generated from the schema in
[`property-reference.md`](./property-reference.md). Provider parameters are normalized 0–1. If this
guide and the schema disagree, the schema wins.

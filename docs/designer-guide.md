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

## Layers, variations and scatter

Every layer is exactly one of these:

- **Single file** — always the same audio.
- **Playlist** — a pool of variations. Each trigger chooses according to the playlist mode:
  - *shuffle* deals every variation once before repeating, and never repeats across a reshuffle;
  - *random* picks weighted by each variation's weight;
  - *round robin* cycles in the order you arranged them;
  - *concurrent* starts every variation together (use for stacked stems that must align).
- **Scatter** — a pool that keeps spawning while the playhead is inside the layer. Use it for rain,
  gravel, chatter and other generative beds.

Playlist options:

- **Weight** makes a variation more or less likely; weights are relative inside the layer.
- **Avoid immediate repeat** keeps the same variation from following itself.
- **Cooldown** is the minimum time before the same variation may return. If every variation is still
  cooling, Sprout plays one anyway and notes the override rather than going silent.

Scatter options:

- **Spawn rate** is spawns per second; **rate random** adds jitter.
- **Max concurrent** caps overlapping spawns. Extra spawns are skipped and logged.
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

Each timeline instance keeps its own playhead and parameter values. Game parameters and playlists are
shared, so variation avoidance still makes sense across one-shots.

## Groups and effects

Use **groups** to route several layers through one bus and one FX chain. Layers without a group go to
the event master chain.

**Where you put an effect decides who applies it.** Layer-track, item and take FX are baked into the
exported audio. Group-folder FX become bank group FX, and event-folder FX become bank master FX; those
are written to the bank and skipped during the bounce, so the game engine applies them. Preview keeps
both audible. Put an effect on the layer/take when it is part of the recorded sound; put it on the
group/event folder when the engine should apply it.

Supported v1 effects: gain, lowpass, highpass, bandpass, peaking, lowshelf, highshelf, compressor and
delay. Effects are processed in the order you arrange them. A processor can be bypassed without
deleting its settings. Use **Sprout: Bank FX...** on the event or group folder to add, edit, remove or
reorder these processors without touching JSON. Custom engine FX must be registered with the
project/provider list; arbitrary VST or CLAP plugins are not used as bank FX.

Preview maps each processor to a registered stock, JSFX or Cabbage provider, then checks the folder's
actual plugin against it and reports — in the Sprout console — whether it is `present`, `missing` (it
names the plugin to add) or `unsupported`, with the provider's fidelity (`exact` or `approximate`) and
tolerance. It also flags any folder plugin that is not a registered provider. Nothing is loaded
automatically and your project is not changed, so put the matching plugin on the event or group folder
for the preview to sound like the bank. Check the report when a preview sounds different from what the
bank describes; an unsupported processor is not a faithful preview.

**Parameter sliders** let the game drive a property while the sound plays. A parameter targets one
scope — bank, event, layer, group or effect — and one property. Examples: layer gain, event pan, FX
cutoff, scatter spawn rate. The exact properties, units and ranges are listed in the generated
[property reference](./property-reference.md).

Parameters can also carry an **envelope** that maps their value or time onto the property:

- *parameter* — transform the slider value itself (for example throttle 0→1 becomes −36→0 dB);
- *timeline seconds* — automate over the event's elapsed time, continuing across loops and jumps;
- *timeline normalised* — automate over 0…1 progress through the timeline.

Outside its points an envelope holds its first or last value. Envelopes never rewind when a segment
loops, so evolving beds keep evolving.

## Previewing in REAPER

The native extension auditions an event inside your project instead of starting a second player.

- **Isolate** mutes everything outside the selected event folder and restores your mute state when you
  stop. Buses and returns keep their state.
- **Space starts preview** when a track inside an event is selected and the transport is stopped.
  The same key ends preview while it is active. The preview action's toolbar button lights while
  preview is active.
- **Loop** repeats the active segment.
- **Switch variations** during a playlist event follows the same weighted/cooldown choice the game
  runtime will make.
- **Scatter preview** creates one item per scheduled spawn, with the same seed the runtime will use,
  so what you hear is what the runtime will schedule.
- **Jumps** and non-reproducible parameter targets are previewed by rendering the relevant segments;
  the preview reports anything it had to approximate.

Preview never edits your project permanently: no leftover items, tracks or undo steps after stopping.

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
- No implicit layer looping: shorten a layer with a duration or provide looped audio for segments.
- No trigger debounce: the game decides whether a repeated trigger should be ignored. Cooldown only
  spaces variation reuse; it never silences a trigger.

## Field cheat sheet

| Concept | What to set | Notes |
| :--- | :--- | :--- |
| Bank | ID, name, optional reverb send | IDs are stable across renames and exports |
| Event | ID, name, type | Action or timeline; timeline also needs a duration |
| Layer | ID, mode | Exactly one of file, playlist, scatter |
| Layer timing | start time, duration | Absolute on the event timeline; duration truncates |
| Playlist | mode, weights, cooldown | Weights must be positive |
| Scatter | rate, jitter, concurrency, spread | Needs a finite layer duration |
| Segment | ID, name, start, end, loop | Half-open spans; gaps are allowed |
| Group | ID, name, FX chain | Optional routing bus |
| Parameter | name, range, target, envelope | One parameter per target property |
| Extension | vendor block | Ignored by the core format |

Parameter scopes, units and ranges are generated from the schema in
[`property-reference.md`](./property-reference.md). If this guide and the schema disagree, the schema
wins.

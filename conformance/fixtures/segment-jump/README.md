# Segment jump fixture

A 20 s timeline bed with four 5 s pitch sections:

| Segment | Bounds | Pitch |
| :--- | :--- | :--- |
| `seg_a` | 0–5 s | 220 Hz (A3) |
| `seg_b` | 5–10 s | 330 Hz (E4) |
| `seg_c` | 10–15 s | 440 Hz (A4) |
| `seg_d` | 15–20 s | 660 Hz (E5) |

`audio/pitches.wav` is synthesised: one mono sine at 48 kHz, 24-bit PCM. Each 5 s section starts at
phase zero and contains a whole number of cycles (1100, 1650, 2200 and 3300), so every segment loops
without a click. There is no silence between sections, so a jump is audible as a pitch change.

The bank uses `defaultCrossfadeSec: 2` so the pitch change is easy to follow without covering the whole segment.
The matching REAPER authoring project is
`reaper-ext/test-project/sprout-segment-jump.rpp`.

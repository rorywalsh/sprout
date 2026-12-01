# Cooldown fixture

A 4-item `round_robin` playlist with `cooldownSec: 0.5`, triggered 10 times at 0.1 s intervals.

- At 0.3 s items `a`, `b` and `c` are still cooling, so `round_robin` skips them and selects `d`.
  That is cooldown **exclusion** (PLA-9, AC-16).
- From 0.4 s every item is cooling. The spec makes cooldown best effort: the normal mode picks
  anyway and a `cooldown_override` observation is logged (PLA-9, Q19, AC-17).

The audio is `sine_1khz.ogg` from `tools/make-fixtures`, so the fixture has no external licence.

# Retrigger-gap fixture

A 2-item `round_robin` playlist with `retriggerSec: 1`, triggered at 0.0, 0.5, 1.0, 1.5 and 2.0 s.

- The triggers at 0.5 s and 1.5 s are inside the global retrigger gap. The layer produces no sound
  and a `retrigger_gap` observation is logged (PLA-11, AC-18).
- The allowed triggers choose `a`, `b`, `a` in round-robin order.
- A skipped trigger still creates its action instance, so the audible voice instances are `act_1`,
  `act_3` and `act_5`.

The audio is `sine_1khz.ogg` from `tools/make-fixtures`, so the fixture has no external licence.

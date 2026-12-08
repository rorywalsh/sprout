# Cooldown fixture

A 4-item `round_robin` playlist with event `cooldownSec: 0.5`, triggered 10 times at 0.1 s intervals.

- The trigger at 0 s starts the event.
- Triggers at 0.1–0.4 s are rejected and logged as `event_cooldown`.
- The trigger at 0.5 s is accepted because exactly 0.5 s has elapsed.
- Triggers at 0.6–0.9 s are rejected again.

Cooldown rejects a trigger; it never delays or queues one (EVT-13, AC-16).

The audio is `sine_1khz.ogg` from `tools/make-fixtures`, so the fixture has no external licence.

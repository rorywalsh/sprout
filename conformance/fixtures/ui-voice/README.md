# UI voice fixture

Short emotional UI prompts, one file per feeling, played round-robin as an action event.

- Audio: `audio/<feeling>.ogg`, Ogg Vorbis, 44.1 kHz stereo, roughly 1 second each.
- Bank: action event `evt_feeling`, `round_robin`, `maxVoices: 1` with `stealPolicy: reject`
  so a new prompt never cuts off the one playing.
- Licence and source: `ATTRIBUTION.md` (CC BY 4.0, not MIT).

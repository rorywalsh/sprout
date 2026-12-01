# Codec fixture

Synthetic audio for the codec and container pipeline (T026). These files are generated,
not sourced, so their format is controlled and their spectra are known.

| File | Format | Purpose |
| :--- | :--- | :--- |
| `audio/tone_48000.wav` | PCM 24-bit, 48 kHz, mono | Required uncompressed codec |
| `audio/tone_48000.ogg` | Vorbis, 48 kHz, stereo | Required compressed codec |
| `audio/tone_44100.ogg` | Vorbis, 44.1 kHz | Rate other than 48 kHz (BANK-12 resampling) |
| `audio/tone_32000.ogg` | Vorbis, 32 kHz, mono | Rate and channel variation |

Negative cases live in their own bundles so each can be validated independently:

- `../unsupported-codec/` — AAC (`.m4a`), not in the supported codec list (AC-9).
- `../container-mismatch/` — Ogg bytes in a `.wav` file (AC-10).
- `../gapless-mp3/` — MP3 used in a looping segment (AC-8 warning).

`pnpm validate` only checks structure until T026 lands; after that it probes these
headers too.

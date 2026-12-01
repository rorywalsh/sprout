# UI voice fixture (placeholder)

Short UI prompts only. A longer vocal phrase lives in `../voice-phrase/`; this directory
is for 0.3–2 s prompts.

- **Licence**: CC0 or CC-BY only. Do **not** use Attribution–NonCommercial — this
  repository is MIT and downstream users must be free to use the fixtures.
- Short UI prompts (0.3–2 s), 48 kHz, mono or stereo, Ogg Vorbis or WAV.
- Names lowercase `[a-z0-9._-]`, e.g. `audio/prompt_confirm_01.ogg`.
- Record source and licence in `ATTRIBUTION.md`.

When files are here, add a `bank.json` with an action event whose playlist uses
`round_robin` (UI prompts are an ordered set, not randomised).

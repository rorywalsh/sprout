# UI voice fixture

Short emotional UI prompts, one file per feeling, intended for round-robin action playback.

**Status: audio pending re-export.** The files currently in this directory were exported from
Audacity with the wrong selection (seven copies of the same 17.7 s track), so they are not
committed and there is no `bank.json` yet.

Expected layout once re-exported:

```
ui-voice/
├─ bank.json            # action event, round_robin over the prompts
├─ ATTRIBUTION.md
└─ audio/
   ├─ anger.ogg
   ├─ bored.ogg
   ├─ confusion.ogg
   ├─ fatigue.ogg
   ├─ happiness.ogg
   ├─ hatred.ogg
   ├─ love.ogg
   └─ scared.ogg
```

Requirements for the re-export:

- One clip per file, 0.3–2 s, 44.1 or 48 kHz, mono or stereo, Ogg Vorbis.
- Names are lowercase `[a-z0-9._-]`, e.g. `audio/anger.ogg`.
- Licence and source are in `ATTRIBUTION.md`; keep the audio out of git until it is correct.

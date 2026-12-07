# Property reference

<!-- Generated from schema/properties.json by scripts/generate-reference.mjs. Do not edit. -->

Schema version 1.0.0. A parameter may target a scope/property pair listed here, or a
`providerParam` declared by a provider manifest (PAR-15); the core validator rejects any other
core property (`PROP-1`, `PROP-2`).

## Parameter scopes

### bank

| Property | Unit | Range | Meaning |
| :--- | :--- | :--- | :--- |
| `reverbSend` | normalized | 0…1 | How much of the event output is sent to the runtime's reverb, if it has one. |

### event

| Property | Unit | Range | Meaning |
| :--- | :--- | :--- | :--- |
| `gainDb` | dB | -96…24 | Event output level in decibels. |
| `pan` | normalized | -1…1 | Event stereo balance, -1 hard left to +1 hard right. |
| `pitchSemitones` | semitones | -48…48 | Event pitch offset in semitones. |

### layer

| Property | Unit | Range | Meaning |
| :--- | :--- | :--- | :--- |
| `gainDb` | dB | -96…24 | Layer level in decibels. |
| `pan` | normalized | -1…1 | Layer stereo balance, -1 hard left to +1 hard right. |
| `pitchSemitones` | semitones | -48…48 | Layer pitch offset in semitones. |
| `spawnRate` | spawns/second | 0…50 | Spawns per second for a scatter layer; 0 silences it. |

### group

| Property | Unit | Range | Meaning |
| :--- | :--- | :--- | :--- |
| `gainDb` | dB | -96…24 | Group bus level in decibels. |
| `pan` | normalized | -1…1 | Group bus stereo balance, -1 hard left to +1 hard right. |

### fx

| Property | Unit | Range | Meaning |
| :--- | :--- | :--- | :--- |
| `gainDb` | dB | -24…24 | Processor gain for gain, peaking and shelf types. |
| `cutoffHz` | Hz | 20…24000 | Filter cutoff or centre frequency in hertz. |
| `q` | ratio | 0.05…20 | Filter resonance. |
| `thresholdDb` | dB | -96…0 | Compressor threshold in decibels relative to full scale. |
| `ratio` | ratio | 1…20 | Compressor ratio, 1:1 to 20:1. |
| `attackMs` | ms | 0…1000 | Compressor attack time in milliseconds. |
| `releaseMs` | ms | 0…5000 | Compressor release time in milliseconds. |
| `kneeDb` | dB | 0…40 | Compressor knee width in decibels. |
| `timeMs` | ms | 0…5000 | Delay time in milliseconds. |
| `feedback` | normalized | 0…0.99 | Delay feedback amount, below 1 to stay stable. |
| `mix` | normalized | 0…1 | Dry/wet mix for time-based processors. |

## FX types and parameters

| Type | Parameters | Required |
| :--- | :--- | :--- |
| `gain` | `gainDb` | `gainDb` |
| `lowpass` | `cutoffHz`, `q` | `cutoffHz` |
| `highpass` | `cutoffHz`, `q` | `cutoffHz` |
| `bandpass` | `cutoffHz`, `q` | `cutoffHz` |
| `peaking` | `cutoffHz`, `q`, `gainDb` | `cutoffHz`, `gainDb` |
| `lowshelf` | `cutoffHz`, `q`, `gainDb` | `cutoffHz`, `gainDb` |
| `highshelf` | `cutoffHz`, `q`, `gainDb` | `cutoffHz`, `gainDb` |
| `compressor` | `thresholdDb`, `ratio`, `attackMs`, `releaseMs`, `kneeDb` | `thresholdDb`, `ratio` |
| `delay` | `timeMs`, `feedback`, `mix` | `timeMs` |

FX parameter units and ranges come from the `fx` scope above.

The standard FX profile is optional: a runtime may declare none, some or all of these types (`FX-7`).

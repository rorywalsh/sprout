// Generated from schema/examples/showcase.bank.json by tools/viewer/build.mjs.
// Do not edit by hand; run `pnpm viewer` to refresh.
window.SPROUT_BANK = {
  "$schema": "https://sprout.example/schema/v1/audio-bank.schema.json",
  "schemaVersion": "1.0.0",
  "bankId": "bank_demo_showcase",
  "name": "VehicleAndAmbienceShowcase",
  "parameters": [
    {
      "id": "param_environment_reverb",
      "name": "environment_reverb",
      "label": "Environment Reverb Send",
      "defaultValue": 0.15,
      "min": 0,
      "max": 1,
      "unit": "normalized",
      "target": {
        "scope": "bank",
        "property": "reverbSend"
      }
    }
  ],
  "events": [
    {
      "id": "evt_footstep_gravel",
      "name": "Footstep_Gravel",
      "type": "action",
      "gainDb": -1,
      "pan": 0,
      "maxVoices": 6,
      "stealPolicy": "oldest",
      "layers": [
        {
          "id": "lyr_gravel_scatter",
          "name": "Gravel Scatter",
          "pitchRandomSemitones": 1.5,
          "gainRandomDb": 2.5,
          "playlist": {
            "mode": "shuffle",
            "avoidImmediateRepeat": true,
            "cooldownSec": 0.08,
            "items": [
              {
                "id": "var_gravel_01",
                "audio": "audio/footstep_gravel_01.wav",
                "weight": 1
              },
              {
                "id": "var_gravel_02",
                "audio": "audio/footstep_gravel_02.wav",
                "weight": 1
              },
              {
                "id": "var_gravel_03",
                "audio": "audio/footstep_gravel_03.wav",
                "weight": 1.2
              },
              {
                "id": "var_gravel_04",
                "audio": "audio/footstep_gravel_04.wav",
                "weight": 0.8
              }
            ]
          }
        },
        {
          "id": "lyr_boot_heel",
          "name": "Boot Heel Weight",
          "gainDb": -4.5,
          "pitchRandomSemitones": 0.5,
          "gainRandomDb": 1,
          "audio": "audio/boot_heel_thump.wav"
        }
      ]
    },
    {
      "id": "evt_ambient_rain",
      "name": "Ambient_Rain",
      "type": "timeline",
      "gainDb": 0,
      "duration": 16,
      "startSegmentId": "seg_calm",
      "maxVoices": 2,
      "edgeFadeSec": 0.01,
      "segments": [
        {
          "id": "seg_calm",
          "name": "CalmLoop",
          "start": 0,
          "end": 8,
          "loop": false
        },
        {
          "id": "seg_storm",
          "name": "StormLoop",
          "start": 8,
          "end": 16,
          "loop": true
        }
      ],
      "groups": [
        {
          "id": "grp_bed",
          "name": "Rain Bed",
          "gainDb": -2,
          "pan": 0,
          "fx": [
            {
              "id": "fx_bed_lpf",
              "type": "lowpass",
              "params": {
                "cutoffHz": 6000,
                "q": 0.7
              }
            }
          ]
        },
        {
          "id": "grp_impacts",
          "name": "Impacts",
          "gainDb": 0,
          "fx": [
            {
              "id": "fx_impacts_comp",
              "type": "compressor",
              "params": {
                "thresholdDb": -18,
                "ratio": 3,
                "attackMs": 10,
                "releaseMs": 120
              }
            }
          ]
        }
      ],
      "fx": [
        {
          "id": "fx_master_trim",
          "type": "gain",
          "params": {
            "gainDb": -1.5
          }
        }
      ],
      "layers": [
        {
          "id": "lyr_rain_bed",
          "name": "Rain Bed",
          "startTime": 0,
          "duration": 16,
          "groupId": "grp_bed",
          "gainDb": -6,
          "audio": "audio/rain_bed_16s.ogg"
        },
        {
          "id": "lyr_drops",
          "name": "Drops",
          "startTime": 4,
          "duration": 12,
          "groupId": "grp_impacts",
          "scatter": {
            "items": [
              {
                "id": "var_drop_01",
                "audio": "audio/drop_01.ogg",
                "weight": 1
              },
              {
                "id": "var_drop_02",
                "audio": "audio/drop_02.ogg",
                "weight": 1
              },
              {
                "id": "var_drop_03",
                "audio": "audio/drop_03.ogg",
                "weight": 0.6
              }
            ],
            "spawnRate": 3,
            "spawnRateRandom": 0.4,
            "maxConcurrent": 6,
            "panSpread": 0.7,
            "gainRandomDb": 6,
            "pitchRandomSemitones": 2
          },
          "extensions": {
            "unity": {
              "spatialise": true
            }
          }
        },
        {
          "id": "lyr_thunder",
          "name": "Thunder",
          "startTime": 12,
          "duration": 4,
          "groupId": "grp_impacts",
          "gainDb": -3,
          "audio": "audio/thunder.ogg"
        }
      ],
      "parameters": [
        {
          "id": "param_intensity",
          "name": "intensity",
          "label": "Storm Intensity",
          "defaultValue": 0.2,
          "min": 0,
          "max": 1,
          "unit": "normalized",
          "target": {
            "scope": "layer",
            "layerId": "lyr_drops",
            "property": "spawnRate"
          },
          "envelope": {
            "enabled": true,
            "domain": "parameter",
            "points": [
              {
                "x": 0,
                "value": 0
              },
              {
                "x": 0.5,
                "value": 3
              },
              {
                "x": 1,
                "value": 12,
                "curve": "smooth"
              }
            ]
          }
        },
        {
          "id": "param_muffle",
          "name": "muffle",
          "label": "Bed Lowpass Cutoff",
          "defaultValue": 6000,
          "min": 120,
          "max": 16000,
          "unit": "hz",
          "target": {
            "scope": "fx",
            "groupId": "grp_bed",
            "fxId": "fx_bed_lpf",
            "property": "cutoffHz"
          }
        }
      ],
      "extensions": {
        "csound": {
          "csd": "extensions/csound/rain.csd"
        }
      }
    }
  ]
}

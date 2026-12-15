// Generated from schema/audio-bank.schema.json by tools/viewer/build.mjs.
// Do not edit by hand; run `pnpm viewer` to refresh.
window.SPROUT_SCHEMA = {
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "$id": "https://sprout.example/schema/v2/audio-bank.schema.json",
  "$comment": "Vendored v2 schema; $id is advisory and never fetched (spec.md VAL-5). Cross-field rules (segment geometry, referential integrity, duplicate parameter targets, file existence) are semantic rules for the validator, not JSON Schema.",
  "title": "Sprout Interactive Audio Bank",
  "description": "Declarative, runtime-independent description of interactive game audio: events, layers, variations, scatter, parameters and timeline branching.",
  "type": "object",
  "additionalProperties": false,
  "required": ["schemaVersion", "bankId", "name", "events"],
  "properties": {
    "$schema": {
      "type": "string",
      "format": "uri"
    },
    "schemaVersion": {
      "type": "string",
      "pattern": "^\\d+\\.\\d+\\.\\d+$",
      "description": "Semantic version of the bank format, for example 2.1.0."
    },
    "bankId": {
      "$ref": "#/$defs/Id",
      "description": "Stable identifier for this bank."
    },
    "name": {
      "type": "string",
      "minLength": 1,
      "description": "Human-readable bank name."
    },
    "parameters": {
      "type": "array",
      "minItems": 1,
      "items": {
        "$ref": "#/$defs/Parameter"
      }
    },
    "events": {
      "type": "array",
      "minItems": 1,
      "items": {
        "$ref": "#/$defs/Event"
      }
    },
    "extensions": {
      "$ref": "#/$defs/Extensions"
    }
  },
  "$defs": {
    "Id": {
      "type": "string",
      "minLength": 1,
      "maxLength": 128,
      "pattern": "^[A-Za-z0-9][A-Za-z0-9._-]*$",
      "description": "Stable identifier, preserved across renames (BANK-9)."
    },
    "ProviderId": {
      "type": "string",
      "minLength": 1,
      "maxLength": 128,
      "pattern": "^[a-z][a-z0-9_.-]*$",
      "description": "Stable provider identifier from the local provider registry; never a path or binary name (EXP-33, PRV-1)."
    },
    "ParameterName": {
      "type": "string",
      "pattern": "^[A-Za-z_][A-Za-z0-9_]{0,63}$",
      "description": "Addressable parameter key used by host code and transition conditions (PAR-2)."
    },
    "GroupName": {
      "type": "string",
      "minLength": 1,
      "maxLength": 64,
      "pattern": "^[A-Za-z0-9][A-Za-z0-9._-]*$",
      "description": "Named variation-group label selected by a trigger argument, for example gravel or concrete (PLA-8)."
    },
    "AudioPath": {
      "type": "string",
      "minLength": 1,
      "pattern": "^[a-z0-9._-]+(/[a-z0-9._-]+)*$",
      "description": "Bundle-relative path to an audio file: lowercase, forward slashes, no traversal (BANK-1, BANK-6)."
    },
    "Extensions": {
      "type": "object",
      "propertyNames": {
        "pattern": "^[a-z][a-z0-9_]*$"
      },
      "additionalProperties": true,
      "description": "Vendor-specific payloads keyed by lowercase slug; core runtimes ignore them (EXT-1…EXT-3)."
    },
    "Parameter": {
      "type": "object",
      "additionalProperties": false,
      "$comment": "defaultValue must lie inside [min, max] and names must be unique per scope; both are semantic rules (PAR-1, PAR-3). Core-property targets use the property's unit from properties.json; providerParam targets are normalized 0..1 (PAR-15, PAR-16).",
      "required": ["id", "name", "defaultValue", "min", "max"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "name": {
          "$ref": "#/$defs/ParameterName"
        },
        "label": {
          "type": "string",
          "minLength": 1
        },
        "defaultValue": {
          "type": "number"
        },
        "min": {
          "type": "number"
        },
        "max": {
          "type": "number"
        },
        "target": {
          "$ref": "#/$defs/ParameterTarget"
        },
        "envelope": {
          "$ref": "#/$defs/Envelope"
        },
        "extensions": {
          "$ref": "#/$defs/Extensions"
        }
      }
    },
    "ParameterTarget": {
      "type": "object",
      "additionalProperties": false,
      "description": "Audio property or provider parameter driven by this parameter (PAR-6, PAR-15).",
      "required": ["scope"],
      "properties": {
        "scope": {
          "enum": ["bank", "event", "layer", "group", "fx"],
          "description": "Which kind of object owns the property."
        },
        "property": {
          "enum": [
            "gainDb",
            "pan",
            "pitchSemitones",
            "reverbSend",
            "spawnRate",
            "cutoffHz",
            "q",
            "thresholdDb",
            "ratio",
            "attackMs",
            "releaseMs",
            "kneeDb",
            "timeMs",
            "feedback",
            "mix"
          ],
          "description": "Core property from the normative vocabulary in schema/properties.json (PROP-1). Mutually exclusive with providerParam."
        },
        "providerParam": {
          "$ref": "#/$defs/ParameterName",
          "description": "Provider-owned parameter id declared by the provider manifest (PRV-2). Mutually exclusive with property and normalized 0..1."
        },
        "layerId": {
          "$ref": "#/$defs/Id"
        },
        "groupId": {
          "$ref": "#/$defs/Id"
        },
        "fxId": {
          "$ref": "#/$defs/Id"
        }
      },
      "oneOf": [
        {
          "required": ["property"]
        },
        {
          "required": ["providerParam"]
        }
      ],
      "allOf": [
        {
          "if": {
            "properties": {
              "scope": {
                "const": "layer"
              }
            },
            "required": ["scope"]
          },
          "then": {
            "required": ["layerId"]
          }
        },
        {
          "if": {
            "properties": {
              "scope": {
                "const": "group"
              }
            },
            "required": ["scope"]
          },
          "then": {
            "required": ["groupId"]
          }
        },
        {
          "if": {
            "properties": {
              "scope": {
                "const": "fx"
              }
            },
            "required": ["scope"]
          },
          "then": {
            "required": ["groupId", "fxId"]
          }
        },
        {
          "if": {
            "required": ["providerParam"]
          },
          "then": {
            "properties": {
              "scope": {
                "enum": ["layer", "fx"]
              }
            }
          }
        }
      ]
    },
    "Envelope": {
      "type": "object",
      "additionalProperties": false,
      "$comment": "Points must be strictly increasing in x; x ranges and exp positivity are semantic rules (ENV-2). Curves are evaluated with the left point's curve: linear, step, smooth (3t²-2t³), exp (positive endpoints only) (ENV-3).",
      "required": ["enabled", "points"],
      "properties": {
        "enabled": {
          "type": "boolean"
        },
        "domain": {
          "enum": ["timeline_seconds", "timeline_normalized"],
          "default": "timeline_normalized",
          "description": "How point x values are interpreted (ENV-1)."
        },
        "points": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/EnvelopePoint"
          }
        }
      }
    },
    "EnvelopePoint": {
      "type": "object",
      "additionalProperties": false,
      "required": ["x", "value"],
      "properties": {
        "x": {
          "type": "number",
          "description": "Position in the envelope's domain."
        },
        "value": {
          "type": "number",
          "description": "Output value in the target property's unit, or normalized 0..1 for providerParam targets (ENV-6)."
        },
        "curve": {
          "enum": ["linear", "step", "smooth", "exp"],
          "default": "linear",
          "description": "Curve leading away from this point (ENV-3)."
        }
      }
    },
    "Event": {
      "type": "object",
      "additionalProperties": false,
      "$comment": "Segment geometry, loop flags, gap behaviour and jump targets are semantic rules (SEG-1…SEG-7, JMP-6, PAR-7).",
      "required": ["id", "name", "type", "layers"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "name": {
          "type": "string",
          "minLength": 1
        },
        "type": {
          "enum": ["action", "timeline"],
          "description": "action fires and forgets; timeline progresses through segments (EVT-1, EVT-2)."
        },
        "gainDb": {
          "type": "number",
          "minimum": -96,
          "maximum": 24,
          "default": 0,
          "description": "Event output level after the master chain, in decibels."
        },
        "pan": {
          "type": "number",
          "minimum": -1,
          "maximum": 1,
          "default": 0,
          "description": "Event stereo balance, -1 hard left to +1 hard right."
        },
        "pitchSemitones": {
          "type": "number",
          "minimum": -48,
          "maximum": 48,
          "default": 0,
          "description": "Event pitch offset in semitones."
        },
        "duration": {
          "type": "number",
          "minimum": 0,
          "description": "Timeline length in seconds; required for timeline events (EVT-3)."
        },
        "maxVoices": {
          "type": "integer",
          "minimum": 1,
          "default": 8,
          "description": "Maximum simultaneous voices for one instance (EVT-6)."
        },
        "stealPolicy": {
          "enum": ["oldest", "newest", "quietest", "reject"],
          "default": "oldest",
          "description": "What to do when maxVoices is exceeded (EVT-6)."
        },
        "cooldownSec": {
          "type": "number",
          "minimum": 0,
          "default": 0,
          "description": "Retrigger cooldown: after an action event instance starts, further triggers are rejected until this many seconds have elapsed (EVT-13)."
        },
        "defaultCrossfadeSec": {
          "type": "number",
          "minimum": 0,
          "maximum": 10,
          "default": 0.05,
          "description": "Crossfade used by transitions that do not specify one (EVT-11)."
        },
        "edgeFadeSec": {
          "type": "number",
          "minimum": 0,
          "maximum": 0.1,
          "default": 0.005,
          "description": "Click-safe fade at every voice start and end (EVT-12)."
        },
        "startSegmentId": {
          "$ref": "#/$defs/Id",
          "description": "Segment a timeline instance starts in (EVT-3)."
        },
        "segments": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/Segment"
          }
        },
        "layers": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/Layer"
          }
        },
        "groups": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/Group"
          }
        },
        "fx": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/FxProcessor"
          },
          "description": "Event master effect chain, processed after group chains (GRP-2)."
        },
        "parameters": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/Parameter"
          }
        },
        "extensions": {
          "$ref": "#/$defs/Extensions"
        }
      },
      "allOf": [
        {
          "if": {
            "properties": {
              "type": {
                "const": "timeline"
              }
            },
            "required": ["type"]
          },
          "then": {
            "required": ["duration", "startSegmentId", "segments"]
          }
        },
        {
          "if": {
            "properties": {
              "type": {
                "const": "action"
              }
            },
            "required": ["type"]
          },
          "then": {
            "not": {
              "anyOf": [
                {
                  "required": ["duration"]
                },
                {
                  "required": ["startSegmentId"]
                },
                {
                  "required": ["segments"]
                }
              ]
            }
          }
        }
      ]
    },
    "Segment": {
      "type": "object",
      "additionalProperties": false,
      "required": ["id", "name", "start", "end"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "name": {
          "type": "string",
          "minLength": 1
        },
        "start": {
          "type": "number",
          "minimum": 0,
          "description": "Segment start in seconds from the event start (SEG-1)."
        },
        "end": {
          "type": "number",
          "minimum": 0,
          "description": "Segment end in seconds; segments are half-open [start, end) (SEG-1)."
        },
        "loop": {
          "type": "boolean",
          "default": false,
          "description": "Repeat this segment instead of advancing when the playhead reaches its end (SEG-5)."
        }
      }
    },
    "Generator": {
      "type": "object",
      "additionalProperties": false,
      "description": "A provider-backed procedural source (SRC-1…SRC-6).",
      "required": ["provider"],
      "properties": {
        "provider": {
          "$ref": "#/$defs/ProviderId"
        },
        "params": {
          "type": "object",
          "default": {},
          "additionalProperties": {
            "type": "number",
            "minimum": 0,
            "maximum": 1
          },
          "description": "Declared public provider parameters, normalized 0..1 (PAR-16, PRV-2)."
        }
      }
    },
    "Layer": {
      "type": "object",
      "additionalProperties": false,
      "$comment": "Exactly one of audio, playlist, scatter or generator must be present (LAY-2). A scatter layer additionally requires a finite duration. Generator layers are action-only in v1 (SRC-2).",
      "required": ["id"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "name": {
          "type": "string"
        },
        "startTime": {
          "type": "number",
          "minimum": 0,
          "default": 0,
          "description": "Position on the event timeline, in seconds (LAY-1)."
        },
        "duration": {
          "type": "number",
          "minimum": 0,
          "description": "How long the layer is audible, in seconds; absent means until the source ends (LAY-1)."
        },
        "gainDb": {
          "type": "number",
          "minimum": -96,
          "maximum": 24,
          "default": 0
        },
        "pan": {
          "type": "number",
          "minimum": -1,
          "maximum": 1,
          "default": 0
        },
        "pitchSemitones": {
          "type": "number",
          "minimum": -48,
          "maximum": 48,
          "default": 0
        },
        "pitchRandomSemitones": {
          "type": "number",
          "minimum": 0,
          "maximum": 24,
          "default": 0,
          "description": "Symmetric per-voice pitch jitter in semitones (LAY-5)."
        },
        "gainRandomDb": {
          "type": "number",
          "minimum": 0,
          "maximum": 24,
          "default": 0,
          "description": "Downward per-voice gain jitter in decibels (LAY-5)."
        },
        "groupId": {
          "$ref": "#/$defs/Id",
          "description": "Group bus this layer routes into; absent routes to the event master (LAY-6)."
        },
        "audio": {
          "$ref": "#/$defs/AudioPath"
        },
        "playlist": {
          "$ref": "#/$defs/Playlist"
        },
        "scatter": {
          "$ref": "#/$defs/Scatter"
        },
        "generator": {
          "$ref": "#/$defs/Generator"
        },
        "extensions": {
          "$ref": "#/$defs/Extensions"
        }
      },
      "oneOf": [
        {
          "required": ["audio"]
        },
        {
          "required": ["playlist"]
        },
        {
          "required": ["scatter"]
        },
        {
          "required": ["generator"]
        }
      ],
      "allOf": [
        {
          "if": {
            "required": ["scatter"]
          },
          "then": {
            "required": ["duration"]
          }
        }
      ]
    },
    "Playlist": {
      "type": "object",
      "additionalProperties": false,
      "required": ["mode", "items"],
      "properties": {
        "mode": {
          "enum": ["random", "shuffle", "round_robin", "concurrent"],
          "description": "How a variation is chosen for each trigger (PLA-1…PLA-5)."
        },
        "avoidImmediateRepeat": {
          "type": "boolean",
          "default": true,
          "description": "Never choose the same variation twice in a row (PLA-2)."
        },
        "selector": {
          "$ref": "#/$defs/ParameterName",
          "description": "Trigger argument name that chooses a named variation group (PLA-8)."
        },
        "defaultGroup": {
          "$ref": "#/$defs/GroupName",
          "description": "Group used when the selector argument is omitted or names no existing group (PLA-10)."
        },
        "items": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/PlaylistItem"
          }
        }
      }
    },
    "PlaylistItem": {
      "type": "object",
      "additionalProperties": false,
      "required": ["id", "audio"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "audio": {
          "$ref": "#/$defs/AudioPath"
        },
        "group": {
          "$ref": "#/$defs/GroupName",
          "description": "Named variation group this item belongs to when the playlist has a selector (PLA-8)."
        },
        "weight": {
          "type": "number",
          "exclusiveMinimum": 0,
          "default": 1,
          "description": "Relative selection weight within its pool or group (PLA-7)."
        },
        "gainDb": {
          "type": "number",
          "minimum": -96,
          "maximum": 24,
          "default": 0
        },
        "pitchSemitones": {
          "type": "number",
          "minimum": -48,
          "maximum": 48,
          "default": 0
        }
      }
    },
    "Scatter": {
      "type": "object",
      "additionalProperties": false,
      "$comment": "Spawn scheduling is deterministic from the runtime seed (SCT-2). No spatial data is carried; runtimes spatialise each spawn (SCT-7).",
      "required": ["items"],
      "properties": {
        "items": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/PlaylistItem"
          }
        },
        "spawnRate": {
          "type": "number",
          "exclusiveMinimum": 0,
          "maximum": 50,
          "default": 4,
          "description": "Nominal spawns per second (SCT-2)."
        },
        "spawnRateRandom": {
          "type": "number",
          "minimum": 0,
          "maximum": 1,
          "default": 0.25,
          "description": "Uniform jitter on each interval, as a fraction of the nominal interval (SCT-2)."
        },
        "maxSpawnCount": {
          "type": "integer",
          "minimum": 0,
          "default": 0,
          "description": "Total spawn cap for one pass; 0 means unlimited (SCT-2)."
        },
        "maxConcurrent": {
          "type": "integer",
          "minimum": 1,
          "default": 8,
          "description": "Simultaneously sounding spawns; overflow spawns are skipped (SCT-5)."
        },
        "avoidImmediateRepeat": {
          "type": "boolean",
          "default": true,
          "description": "Never choose the same variation twice in a row (SCT-4)."
        },
        "cooldownSec": {
          "type": "number",
          "minimum": 0,
          "default": 0,
          "description": "Minimum time before the same variation may spawn again (SCT-4)."
        },
        "panSpread": {
          "type": "number",
          "minimum": 0,
          "maximum": 1,
          "default": 0.5,
          "description": "Per-spawn pan jitter, uniformly inside ±panSpread (SCT-4)."
        },
        "gainRandomDb": {
          "type": "number",
          "minimum": 0,
          "maximum": 24,
          "default": 0,
          "description": "Downward per-spawn gain jitter in decibels (SCT-4)."
        },
        "pitchRandomSemitones": {
          "type": "number",
          "minimum": 0,
          "maximum": 24,
          "default": 0,
          "description": "Symmetric per-spawn pitch jitter in semitones (SCT-4)."
        }
      }
    },
    "Group": {
      "type": "object",
      "additionalProperties": false,
      "required": ["id", "name"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "name": {
          "type": "string",
          "minLength": 1
        },
        "gainDb": {
          "type": "number",
          "minimum": -96,
          "maximum": 24,
          "default": 0
        },
        "pan": {
          "type": "number",
          "minimum": -1,
          "maximum": 1,
          "default": 0
        },
        "fx": {
          "type": "array",
          "minItems": 1,
          "items": {
            "$ref": "#/$defs/FxProcessor"
          },
          "description": "Ordered effect chain applied to this group bus (GRP-1, FX-2)."
        },
        "extensions": {
          "$ref": "#/$defs/Extensions"
        }
      }
    },
    "FxProcessor": {
      "type": "object",
      "additionalProperties": false,
      "required": ["id", "type"],
      "properties": {
        "id": {
          "$ref": "#/$defs/Id"
        },
        "type": {
          "enum": [
            "gain",
            "lowpass",
            "highpass",
            "bandpass",
            "peaking",
            "lowshelf",
            "highshelf",
            "compressor",
            "delay"
          ],
          "description": "Processor type; supports vary by runtime (FX-1, FX-4)."
        },
        "bypass": {
          "type": "boolean",
          "default": false
        },
        "params": {
          "type": "object",
          "description": "Type-specific parameters; required, and restricted to the type (FX-3)."
        },
        "extensions": {
          "$ref": "#/$defs/Extensions"
        }
      },
      "allOf": [
        {
          "if": {
            "properties": {
              "type": {
                "const": "gain"
              }
            },
            "required": ["type"]
          },
          "then": {
            "required": ["params"],
            "properties": {
              "params": {
                "$ref": "#/$defs/FxParamsGain"
              }
            }
          }
        },
        {
          "if": {
            "properties": {
              "type": {
                "enum": ["lowpass", "highpass", "bandpass"]
              }
            },
            "required": ["type"]
          },
          "then": {
            "required": ["params"],
            "properties": {
              "params": {
                "$ref": "#/$defs/FxParamsFilter"
              }
            }
          }
        },
        {
          "if": {
            "properties": {
              "type": {
                "enum": ["peaking", "lowshelf", "highshelf"]
              }
            },
            "required": ["type"]
          },
          "then": {
            "required": ["params"],
            "properties": {
              "params": {
                "$ref": "#/$defs/FxParamsShelf"
              }
            }
          }
        },
        {
          "if": {
            "properties": {
              "type": {
                "const": "compressor"
              }
            },
            "required": ["type"]
          },
          "then": {
            "required": ["params"],
            "properties": {
              "params": {
                "$ref": "#/$defs/FxParamsCompressor"
              }
            }
          }
        },
        {
          "if": {
            "properties": {
              "type": {
                "const": "delay"
              }
            },
            "required": ["type"]
          },
          "then": {
            "required": ["params"],
            "properties": {
              "params": {
                "$ref": "#/$defs/FxParamsDelay"
              }
            }
          }
        }
      ]
    },
    "FxParamsGain": {
      "type": "object",
      "additionalProperties": false,
      "required": ["gainDb"],
      "properties": {
        "gainDb": {
          "type": "number",
          "minimum": -24,
          "maximum": 24,
          "description": "Processor gain in decibels."
        }
      }
    },
    "FxParamsFilter": {
      "type": "object",
      "additionalProperties": false,
      "required": ["cutoffHz"],
      "properties": {
        "cutoffHz": {
          "type": "number",
          "minimum": 20,
          "maximum": 24000,
          "description": "Filter cutoff frequency in hertz."
        },
        "q": {
          "type": "number",
          "minimum": 0.05,
          "maximum": 20,
          "default": 0.707,
          "description": "Filter resonance."
        }
      }
    },
    "FxParamsShelf": {
      "type": "object",
      "additionalProperties": false,
      "required": ["cutoffHz", "gainDb"],
      "properties": {
        "cutoffHz": {
          "type": "number",
          "minimum": 20,
          "maximum": 24000,
          "description": "Filter corner frequency in hertz."
        },
        "q": {
          "type": "number",
          "minimum": 0.05,
          "maximum": 20,
          "default": 0.707,
          "description": "Filter resonance."
        },
        "gainDb": {
          "type": "number",
          "minimum": -24,
          "maximum": 24,
          "description": "Boost or cut in decibels."
        }
      }
    },
    "FxParamsCompressor": {
      "type": "object",
      "additionalProperties": false,
      "required": ["thresholdDb", "ratio"],
      "properties": {
        "thresholdDb": {
          "type": "number",
          "minimum": -96,
          "maximum": 0,
          "description": "Threshold in decibels relative to full scale."
        },
        "ratio": {
          "type": "number",
          "minimum": 1,
          "maximum": 20,
          "description": "Compression ratio."
        },
        "attackMs": {
          "type": "number",
          "minimum": 0,
          "maximum": 1000,
          "default": 10,
          "description": "Attack time in milliseconds."
        },
        "releaseMs": {
          "type": "number",
          "minimum": 0,
          "maximum": 5000,
          "default": 100,
          "description": "Release time in milliseconds."
        },
        "kneeDb": {
          "type": "number",
          "minimum": 0,
          "maximum": 40,
          "default": 6,
          "description": "Knee width in decibels."
        }
      }
    },
    "FxParamsDelay": {
      "type": "object",
      "additionalProperties": false,
      "required": ["timeMs"],
      "properties": {
        "timeMs": {
          "type": "number",
          "minimum": 0,
          "maximum": 5000,
          "description": "Delay time in milliseconds."
        },
        "feedback": {
          "type": "number",
          "minimum": 0,
          "maximum": 0.99,
          "default": 0.3,
          "description": "Feedback amount; below 1 to stay stable."
        },
        "mix": {
          "type": "number",
          "minimum": 0,
          "maximum": 1,
          "default": 0.3,
          "description": "Dry/wet mix."
        }
      }
    }
  }
}

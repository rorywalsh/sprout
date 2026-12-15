# Validation Codes

Every diagnostic has a stable code, the JSON pointer of the offending value, and a designer-facing
message. This table is the reference required by `spec.md` VAL-2 and DOC-3.

Warnings do not fail validation unless `--strict-warnings` is passed.

| Code | Severity | Cause | Fix |
| :--- | :--- | :--- | :--- |
| `BUNDLE_NOT_FOUND` | error | The bundle path does not exist. | Pass the bundle directory or its `bank.json`. |
| `BUNDLE_NO_BANK` | error | The directory has no `bank.json` at its root. | Export the bundle again (BANK-1). |
| `BUNDLE_UNREADABLE` | error | The file exists but cannot be read. | Check permissions and that it is not locked. |
| `BUNDLE_INVALID_JSON` | error | `bank.json` is not valid JSON. | Re-export; do not hand-edit (BANK-2). |
| `SCHEMA_REQUIRED` | error | A required property is missing. | Add it; see `spec.md` §6 for the object's shape. |
| `SCHEMA_UNKNOWN_PROPERTY` | error | A property is not in the schema (strict mode). | Remove it, or move it under `extensions` (BANK-7, EXT-1). |
| `SCHEMA_ENUM` | error | A value is outside its allowed set. | Pick one of the listed values. |
| `SCHEMA_TYPE` | error | A value has the wrong JSON type. | Use the type shown in the message. |
| `SCHEMA_PATTERN` | error | A string does not match its required format. | Fix the format; see the field description. |
| `SCHEMA_MIN_ITEMS` | error | An array that must have entries is empty. | Add at least one entry. |
| `SCHEMA_RANGE` | error | A number is outside its legal range. | Clamp it to the documented range. |
| `SCHEMA_INVALID` | error | Any other schema violation. | Follow the message at the pointer. |
| `BANK_PATH_ESCAPE` | error | An audio path uses `..` to leave the bundle. | Keep every reference inside the bundle (BANK-1). |
| `BANK_PATH_INVALID` | error | An audio path has illegal characters or shape. | Use lowercase letters, digits, `.`, `_`, `-` and `/` (BANK-6). |
| `BANK_AUDIO_MISSING` | error | A referenced audio file is not in the bundle. | Re-export, or add the file (BANK-5). |
| `AUDIO_UNREADABLE` | error | The audio header cannot be parsed. | Re-encode the file. |
| `AUDIO_CONTAINER_MISMATCH` | error | The file's bytes do not match its extension. | Rename to the real container, or re-encode (BANK-13). |
| `AUDIO_UNSUPPORTED_CODEC` | error | The codec is not supported by the format. | Use WAV or Ogg Vorbis; Opus, FLAC and MP3 are optional (BANK-10). |
| `AUDIO_INVALID_FORMAT` | error | WAV is not PCM 48 kHz / 16- or 24-bit / mono or stereo, or has too many channels. | Re-encode to the required format (BANK-4). |
| `AUDIO_GAPLESS_UNSAFE` | warning | A lossy file without trim metadata is used in a looping layer. | Use Ogg Vorbis or Opus for looped audio (BANK-11). |
| `BANK_DUPLICATE_EVENT_ID` | error | Two events share an id. | Event ids are unique bank-wide (BANK-9). |
| `EVT_DUPLICATE_LAYER_ID` | error | Two layers in one event share an id. | Make layer ids unique within the event. |
| `EVT_DUPLICATE_GROUP_ID` | error | Two groups in one event share an id. | Make group ids unique within the event. |
| `EVT_DUPLICATE_FX_ID` | error | Two processors in one event share an id. | FX ids are unique per event, across master and group chains. |
| `EVT_DUPLICATE_ITEM_ID` | error | Two playlist or scatter items in one event share an id. | Make item ids unique within the event. |
| `SEG_DUPLICATE_ID` | error | Two segments share an id. | Make segment ids unique within the event. |
| `PAR_DUPLICATE_ID` | error | Two parameters in one scope share an id. | Make parameter ids unique in their scope. |
| `PAR_DUPLICATE_NAME` | error | Two parameters in one scope share a name. | Names are the addressable key; make them unique (PAR-3). |
| `PAR_DUPLICATE_TARGET` | error | Two parameters drive the same `(scope, owner, property)`. | Keep one parameter per property (PAR-7). |
| `PAR_RANGE` | error | A parameter has `min >= max`. | Fix the range. |
| `PAR_DEFAULT_RANGE` | error | `defaultValue` is outside `[min, max]`. | Move the default into range. |
| `SEG_UNKNOWN_START` | error | `startSegmentId` names no segment. | Point it at an existing segment (EVT-3). |
| `SEG_EMPTY` | error | A segment has `start >= end`. | Segments must be positive-length spans (SEG-1). |
| `SEG_OUT_OF_RANGE` | error | A segment ends after `event.duration`. | Shorten it or extend the duration. |
| `SEG_UNORDERED` | error | Segments are not in ascending `start` order. | Reorder them (SEG-2). |
| `SEG_OVERLAP` | error | Two segments overlap. | Segments must not overlap; use layers for concurrent content (SEG-2). |
| `ENV_NOT_MONOTONIC` | error | Envelope x values do not increase strictly. | Sort and de-duplicate points (ENV-2). |
| `ENV_X_RANGE` | error | An envelope point is outside its domain. | Keep `timeline_seconds` x non-negative and `timeline_normalized` x within 0…1 (ENV-2). |
| `PAR_UNKNOWN_LAYER` | error | A target names a layer that does not exist. | Fix `layerId` (PROP-2). |
| `PAR_UNKNOWN_GROUP` | error | A target names a group that does not exist (or `master`). | Fix `groupId` (PROP-2). |
| `PAR_UNKNOWN_FX` | error | A target names an FX processor that is not in that chain. | Fix `fxId` (FX-5). |
| `PAR_UNKNOWN_PROPERTY` | error | A property is illegal for its target scope. | Use a property from the vocabulary for that scope (§6.7). |
| `FX_UNKNOWN_PARAM` | error | An FX processor type has no such parameter. | Use a parameter the type supports (FX-3). |
| `LAY_UNKNOWN_GROUP` | error | A layer routes to a group that does not exist. | Fix `groupId` (LAY-6). |
| `PAR_NO_TARGET` | warning | A parameter drives nothing. | Add a target, or remove it. |
| `PAR_BANK_TARGET_AMBIGUOUS` | warning | A bank parameter targets an event/layer/group/FX. | Bank parameters should target bank properties (PAR-4). |
| `GRP_UNUSED` | warning | A group has no layers routed to it. | Route a layer, or remove the group. |
| `PAR_SPAWN_RATE_NOT_SCATTER` | warning | A parameter targets `spawnRate` on a non-scatter layer. | `spawnRate` only affects scatter layers (SCT-8). |
| `ENV_EXP_NONPOSITIVE` | warning | `exp` interpolation spans a value ≤ 0. | Exp needs positive endpoints; it falls back to linear (ENV-3). |
| `LAY_DURATION_TRUNCATED` | warning | A layer's `duration` is shorter than its source audio. | Shorten the source, extend the layer, or remove `duration` (LAY-7). |
| `PLA_CONCURRENT_UNEQUAL` | warning | `concurrent` playlist items differ in length by more than 50 ms. | Trim them to one length, or set a layer duration for even truncation (Q7). |
| `PLA_GROUP_NO_SELECTOR` | error | A playlist item has a `group` label but the playlist declares no `selector`. | Add `selector` naming the trigger argument that chooses a group (PLA-8). |
| `PLA_UNKNOWN_DEFAULT_GROUP` | error | `playlist.defaultGroup` names no group used by any item. | Set it to one of the item `group` labels, or remove it (PLA-9). |

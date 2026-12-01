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

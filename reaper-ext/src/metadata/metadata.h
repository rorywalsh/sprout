#pragma once

#include <map>
#include <string>
#include <vector>

namespace sprout::metadata {

// Canonical metadata keys, without REAPER's "P_EXT:" prefix. These are the only
// names the exporter emits, so a hand-edited project and an authored one cannot
// drift apart (EXP-5).
inline constexpr const char* kBankIdKey = "SPROUT_BANK_ID";
inline constexpr const char* kBankNameKey = "SPROUT_BANK_NAME";
inline constexpr const char* kEventIdKey = "SPROUT_EVENT_ID";
inline constexpr const char* kEventTypeKey = "SPROUT_EVENT_TYPE";
inline constexpr const char* kEventSlugKey = "SPROUT_EVENT_SLUG";
// Event-level jump timing (EVT-11, EVT-12). Values are seconds; absent keys use
// the schema defaults (0.05 s crossfade, 0.005 s edge fade).
inline constexpr const char* kDefaultCrossfadeKey = "SPROUT_EVENT_DEFAULT_CROSSFADE";
inline constexpr const char* kEdgeFadeKey = "SPROUT_EVENT_EDGE_FADE";
inline constexpr const char* kLayerIdKey = "SPROUT_LAYER_ID";
inline constexpr const char* kLayerSlugKey = "SPROUT_LAYER_SLUG";
inline constexpr const char* kGroupIdKey = "SPROUT_GROUP_ID";
// Canonical bank FX chain on an event/group folder: `id|type|bypass|k=v,k=v`
// per processor, processors separated by `;` (EXP-31, EXP-32).
inline constexpr const char* kFxKey = "SPROUT_FX";
// Custom extension FX on an event/group folder:
// `id|vendor|provider|bypass|k=v,k=v` per processor, separated by `;`
// (EXP-33). Only a stable provider id and declared public values are stored.
inline constexpr const char* kExtFxKey = "SPROUT_EXT_FX";
inline constexpr const char* kVariationIdKey = "SPROUT_VARIATION_ID";
inline constexpr const char* kVariationSlugKey = "SPROUT_VARIATION_SLUG";
inline constexpr const char* kVariationWeightKey = "SPROUT_VARIATION_WEIGHT";
inline constexpr const char* kVariationCooldownKey = "SPROUT_VARIATION_COOLDOWN";
inline constexpr const char* kPlaylistModeKey = "SPROUT_PLAYLIST_MODE";
inline constexpr const char* kPlaylistCooldownKey = "SPROUT_PLAYLIST_COOLDOWN";
inline constexpr const char* kPlaylistAvoidRepeatKey = "SPROUT_PLAYLIST_AVOID_REPEAT";
inline constexpr const char* kScatterRateKey = "SPROUT_SCATTER_RATE";
inline constexpr const char* kScatterRateRandomKey = "SPROUT_SCATTER_RATE_RANDOM";
inline constexpr const char* kScatterMaxCountKey = "SPROUT_SCATTER_MAX_COUNT";
inline constexpr const char* kScatterMaxConcurrentKey = "SPROUT_SCATTER_MAX_CONCURRENT";
inline constexpr const char* kScatterPanSpreadKey = "SPROUT_SCATTER_PAN_SPREAD";
inline constexpr const char* kScatterGainRandomKey = "SPROUT_SCATTER_GAIN_RANDOM_DB";
inline constexpr const char* kScatterPitchRandomKey = "SPROUT_SCATTER_PITCH_RANDOM";
inline constexpr const char* kScatterCooldownKey = "SPROUT_SCATTER_COOLDOWN";
inline constexpr const char* kScatterAvoidRepeatKey = "SPROUT_SCATTER_AVOID_REPEAT";
inline constexpr const char* kSegmentIdKey = "SPROUT_SEGMENT_ID";
inline constexpr const char* kSegmentLoopKey = "SPROUT_SEGMENT_LOOP";
inline constexpr const char* kStartSegmentKey = "SPROUT_START_SEGMENT";

// Bank parameters are one key per parameter: SPROUT_PARAM_<name> = <value>.
// The value format belongs to the bank inspector (T083); metadata round-trips
// it verbatim so authoring and export agree.
inline constexpr const char* kBankParameterPrefix = "SPROUT_PARAM_";

/** A flat bag of canonical key/value metadata, as read from P_EXT state. */
using Fields = std::map<std::string, std::string>;

enum class Severity { Warning, Error };

struct Issue {
  Severity severity = Severity::Error;
  std::string key;
  std::string message;
};

/** One canonical core processor in an event or group bank FX chain (FX-1…FX-3). */
struct FxSpec {
  std::string id;
  std::string type;
  bool bypass = false;
  std::map<std::string, double> params;
};

/** True for the core processor types in FX-1. */
bool isKnownFxType(const std::string& type);

/**
 * Decode `SPROUT_FX`: `id|type|bypass|k=v,k=v` per processor, separated by `;`.
 * Invalid processors are reported and skipped (EXP-32, FX-1…FX-3).
 */
bool parseFxChain(const std::string& spec, std::vector<FxSpec>& fx,
                  std::vector<Issue>& issues);

/** Encode a canonical chain in the same `SPROUT_FX` format. */
std::string serialiseFxChain(const std::vector<FxSpec>& fx);

/** One custom extension FX descriptor (EXP-33): provider id plus public params. */
struct ExtFxSpec {
  std::string id;
  std::string vendor;
  std::string provider;
  bool bypass = false;
  std::map<std::string, double> params;
};

/** Schema vendor slug: lowercase letter, then lowercase/digit/underscore. */
bool isValidVendorSlug(const std::string& value);

/**
 * Decode `SPROUT_EXT_FX`: `id|vendor|provider|bypass|k=v,k=v` per processor,
 * separated by `;`. Invalid processors are reported and skipped (EXP-33).
 */
bool parseExtFxChain(const std::string& spec, std::vector<ExtFxSpec>& fx,
                     std::vector<Issue>& issues);

/** Encode a custom chain in the same `SPROUT_EXT_FX` format. */
std::string serialiseExtFxChain(const std::vector<ExtFxSpec>& fx);

struct BankMetadata {
  std::string id;
  std::string name;
  /** Parameter name (the SPROUT_PARAM_ suffix) to its serialised value. */
  Fields parameters;
};

struct EventMetadata {
  std::string id;
  std::string type;
};

struct SegmentMetadata {
  std::string id;
  bool loop = false;
};

/** Canonical schema `Id` rule (BANK-9): 1..128 chars, letter/digit first. */
bool isValidId(const std::string& value);

/** Canonical schema `ParameterName` rule (PAR-2). */
bool isValidParameterName(const std::string& value);

/** Export slug: lowercase letters, digits and single hyphens, 1..64 chars. */
bool isValidSlug(const std::string& value);

/** `action` or `timeline`; empty is not valid. */
bool isValidEventType(const std::string& value);

/**
 * Region metadata is stored on the event track, scoped by region GUID, because
 * REAPER regions have no P_EXT state: SPROUT_SEGMENT_ID:<guid> and
 * SPROUT_SEGMENT_LOOP:<guid>. GUIDs are stored without their braces.
 */
std::string normaliseGuid(const std::string& guid);
std::string normaliseRegionGuid(const std::string& guid);
std::string regionScopedKey(const char* key, const std::string& regionGuid);

/**
 * Validate and decode metadata. Values are copied through unchanged so callers
 * can show the bad value; problems are appended to `issues` and never repaired
 * silently (EXP-5).
 */
void parseBank(const Fields& fields, BankMetadata& bank, std::vector<Issue>& issues);
void parseEvent(const Fields& fields, EventMetadata& event, std::vector<Issue>& issues);
void parseSegment(const Fields& fields, SegmentMetadata& segment, std::vector<Issue>& issues);

/** Emit the canonical keys for a value; round-trips through the parsers above. */
Fields serialise(const BankMetadata& bank);
Fields serialise(const EventMetadata& event);
Fields serialise(const SegmentMetadata& segment);

}  // namespace sprout::metadata

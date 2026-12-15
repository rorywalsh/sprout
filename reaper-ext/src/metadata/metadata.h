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
// Event retrigger cooldown in seconds (EVT-13); absent/zero disables it.
inline constexpr const char* kEventCooldownKey = "SPROUT_EVENT_COOLDOWN";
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
inline constexpr const char* kVariationGroupKey = "SPROUT_VARIATION_GROUP";
inline constexpr const char* kPlaylistModeKey = "SPROUT_PLAYLIST_MODE";
inline constexpr const char* kPlaylistAvoidRepeatKey = "SPROUT_PLAYLIST_AVOID_REPEAT";
inline constexpr const char* kPlaylistSelectorKey = "SPROUT_PLAYLIST_SELECTOR";
inline constexpr const char* kPlaylistDefaultGroupKey = "SPROUT_PLAYLIST_DEFAULT_GROUP";
// Lane-to-group fallback map on a playlist track: `lane=group` records
// separated by `;`. Keeps variation groups attached to a lane when REAPER
// replaces an item with a new source (EXP-40).
inline constexpr const char* kPlaylistGroupsKey = "SPROUT_PLAYLIST_GROUPS";
// Declared variation-group labels on a playlist track: `;`-separated names.
// Lets the workspace declare groups once and assign them with dropdowns.
inline constexpr const char* kPlaylistGroupNamesKey = "SPROUT_PLAYLIST_GROUP_NAMES";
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

// Runtime parameter records on an event or group folder (PAR-1…PAR-11):
// `key=value` fields separated by `,`, records separated by `;`. The canonical
// field order is id,name,min,max,default,label,scope,owner ids,binding.
inline constexpr const char* kParamsKey = "SPROUT_PARAMS";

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

/**
 * Repair tokens in a `SPROUT_FX` chain whose id field is empty by assigning a
 * deterministic recovered id. Used to recover projects written by older
 * builds; callers should persist the returned chain.
 */
std::string repairMissingFxIds(const std::string& spec);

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

/** One target binding on a runtime parameter (PAR-6, PROP-2). */
struct ParameterTarget {
  std::string scope;  // bank | event | layer | group | fx
  std::string layerId;
  std::string groupId;
  std::string fxId;
  std::string property;
  std::string providerParam;
};

/** One runtime parameter record from SPROUT_PARAMS (PAR-1…PAR-11). */
struct ParameterSpec {
  std::string id;
  std::string name;
  std::string label;
  double defaultValue = 0;
  double min = 0;
  double max = 1;
  bool hasTarget = false;
  ParameterTarget target;
};

/** True for the core property names in PROP-1 (camelCase identifiers). */
bool isValidPropertyName(const std::string& value);

/**
 * Legal range for a core property target. Returns false when the scope/property
 * pair is not in the core vocabulary. `fx` properties vary by processor type
 * and are checked against the standard FX table instead.
 */
bool propertyRange(const std::string& scope, const std::string& property,
                   double& min, double& max);

/**
 * Decode `SPROUT_PARAMS`. Invalid records are reported and still appended so a
 * caller can show the bad value; never repaired silently (EXP-5).
 */
bool parseParameters(const std::string& spec, std::vector<ParameterSpec>& parameters,
                     std::vector<Issue>& issues);

/** Encode the canonical `SPROUT_PARAMS` form. */
std::string serialiseParameters(const std::vector<ParameterSpec>& parameters);

/** Stable key for duplicate-target detection; empty when there is no target. */
std::string parameterTargetKey(const ParameterSpec& parameter);

/**
 * Provider parameters declared by manifests, keyed by stable provider id.
 * The core validator cannot load provider code; callers supply this catalog
 * from the local registry (PAR-15, PRV-1).
 */
struct ProviderCatalog {
  std::map<std::string, std::vector<std::string>> parameters;
};

/** Resolve a target owner id to the provider that owns it. */
struct ParameterProviderMapping {
  std::map<std::string, std::string> fxProviders;
  std::map<std::string, std::string> layerProviders;
};

/**
 * Check `providerParam` targets against the local provider catalog. Unknown
 * providers and undeclared parameters are errors; an unresolved target owner
 * is a warning because the runtime may still supply the mapping (PAR-15).
 */
void validateParameterProviders(const std::vector<ParameterSpec>& parameters,
                                const ParameterProviderMapping& mapping,
                                const ProviderCatalog& catalog,
                                std::vector<Issue>& issues);

struct BankMetadata {
  std::string id;
  std::string name;
  /** Parameter name (the SPROUT_PARAM_ suffix) to its serialised value. */
  Fields parameters;
  /** Typed runtime parameters from SPROUT_PARAMS. */
  std::vector<ParameterSpec> parameterSpecs;
};

struct EventMetadata {
  std::string id;
  std::string type;
  /** Typed runtime parameters from SPROUT_PARAMS. */
  std::vector<ParameterSpec> parameters;
};

struct SegmentMetadata {
  std::string id;
  bool loop = false;
};

/** Canonical schema `Id` rule (BANK-9): 1..128 chars, letter/digit first. */
bool isValidId(const std::string& value);

/** Canonical schema `ParameterName` rule (PAR-2). */
bool isValidParameterName(const std::string& value);

/** Canonical schema `GroupName` rule (PLA-8). */
bool isValidVariationGroupName(const std::string& value);

/**
 * Decode `SPROUT_PLAYLIST_GROUPS`: `lane=group` records separated by `;`.
 * Invalid records are reported and skipped (EXP-40).
 */
bool parsePlaylistGroups(const std::string& spec,
                         std::map<int, std::string>& groups,
                         std::vector<Issue>& issues);

/** Encode `SPROUT_PLAYLIST_GROUPS` in ascending lane order. */
std::string serialisePlaylistGroups(const std::map<int, std::string>& groups);

/** Decode `SPROUT_PLAYLIST_GROUP_NAMES`: `;`-separated group labels. */
bool parseVariationGroupNames(const std::string& spec,
                              std::vector<std::string>& names,
                              std::vector<Issue>& issues);

/** Encode declared variation-group labels in order. */
std::string serialiseVariationGroupNames(const std::vector<std::string>& names);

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

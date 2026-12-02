#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace sprout::model {

// ---------------------------------------------------------------------------
// Bank model (subset needed by export and preview: T065)
// ---------------------------------------------------------------------------

enum class PlaylistMode { Random, Shuffle, RoundRobin, Concurrent };

struct PlaylistItem {
  std::string id;
  std::string audio;
  double weight = 1;
  std::optional<double> cooldownSec;
  double gainDb = 0;
  double pitchSemitones = 0;
};

struct Playlist {
  PlaylistMode mode = PlaylistMode::Random;
  bool avoidImmediateRepeat = true;
  double cooldownSec = 0;
  double retriggerSec = 0;
  std::vector<PlaylistItem> items;
};

struct Scatter {
  std::vector<PlaylistItem> items;
  double spawnRate = 4;
  double spawnRateRandom = 0.25;
  int maxSpawnCount = 0;
  int maxConcurrent = 8;
  bool avoidImmediateRepeat = true;
  double cooldownSec = 0;
  double panSpread = 0.5;
  double gainRandomDb = 0;
  double pitchRandomSemitones = 0;
};

struct Layer {
  std::string id;
  std::string name;
  std::string audio;
  std::string groupId;
  double startTime = 0;
  std::optional<double> duration;
  double gainDb = 0;
  double pan = 0;
  double pitchSemitones = 0;
  double gainRandomDb = 0;
  double pitchRandomSemitones = 0;
  std::optional<Playlist> playlist;
  std::optional<Scatter> scatter;
};

struct Segment {
  std::string id;
  std::string name;
  double start = 0;
  double end = 0;
  bool loop = false;
};

enum class Curve { Linear, Step, Smooth, Exp };

struct EnvelopePoint {
  double x = 0;
  double value = 0;
  Curve curve = Curve::Linear;
};

enum class EnvelopeDomain { Parameter, TimelineSeconds, TimelineNormalized };

struct Envelope {
  bool enabled = false;
  EnvelopeDomain domain = EnvelopeDomain::TimelineNormalized;
  std::vector<EnvelopePoint> points;
};

enum class TargetScope { Bank, Event, Layer, Group, Fx };

struct ParameterTarget {
  TargetScope scope = TargetScope::Event;
  std::string layerId;
  std::string groupId;
  std::string fxId;
  std::string property;
};

struct Parameter {
  std::string id;
  std::string name;
  double defaultValue = 0;
  double min = 0;
  double max = 1;
  std::optional<ParameterTarget> target;
  std::optional<Envelope> envelope;
};

enum class StealPolicy { Oldest, Newest, Quietest, Reject };

struct Event {
  std::string id;
  std::string name;
  std::string type;
  double duration = 0;
  std::optional<std::string> startSegmentId;
  int maxVoices = 8;
  StealPolicy stealPolicy = StealPolicy::Oldest;
  std::vector<Segment> segments;
  std::vector<Layer> layers;
  std::vector<Parameter> parameters;
};

struct Bank {
  std::string schemaVersion;
  std::string bankId;
  std::string name;
  std::vector<Event> events;
  std::vector<Parameter> parameters;
};

/** Parse bank.json. Returns false and fills `error` on a bad document. */
bool loadBankFile(const std::string& path, Bank& bank, std::string& error);

// ---------------------------------------------------------------------------
// Deterministic selection (mirrors packages/player/src/{random,select}.ts)
// ---------------------------------------------------------------------------

/** xoshiro128** seeded through splitmix32, identical to the TypeScript runtime. */
class Rng {
 public:
  explicit Rng(std::uint32_t seed);
  double next();
  int integer(int maxExclusive);

 private:
  std::uint32_t s0_ = 0;
  std::uint32_t s1_ = 0;
  std::uint32_t s2_ = 0;
  std::uint32_t s3_ = 0;
};

std::uint32_t hashSeed(std::uint32_t seed, const std::string& eventId, const std::string& layerId,
                       int pass);

struct SelectionState {
  std::optional<std::string> lastPickId;
  std::vector<std::string> shuffleOrder;
  int roundRobinIndex = 0;
  std::map<std::string, double> lastStart;
  /** Event time of the last play, used by the global retrigger gap (PLA-11). */
  std::optional<double> lastPlayAt;
};

struct SelectionRequest {
  const std::vector<PlaylistItem>* items = nullptr;
  PlaylistMode mode = PlaylistMode::Random;
  bool avoidImmediateRepeat = true;
  double cooldownSec = 0;
  double now = 0;
  /** Minimum time between any two plays; earlier triggers are silent (PLA-11). */
  double retriggerSec = 0;
};

struct SelectionResult {
  std::vector<PlaylistItem> picks;
  SelectionState state;
  bool cooldownOverridden = false;
  /** True when the global retrigger gap suppressed this trigger (PLA-11). */
  bool retriggerSkipped = false;
};

SelectionResult selectVariations(const SelectionState& state, const SelectionRequest& request,
                                 Rng& rng);

// ---------------------------------------------------------------------------
// Scatter scheduling (mirrors packages/player/src/scatter.ts)
// ---------------------------------------------------------------------------

struct ScatterConfig {
  const Scatter* scatter = nullptr;
  std::string eventId;
  std::string layerId;
  int pass = 0;
  std::uint32_t baseSeed = 0;
  double layerStart = 0;
  double layerEnd = 0;
  double entryTime = 0;
  double spawnRate = 0;
};

struct ScatterSpawn {
  double at = 0;
  std::string itemId;
  std::string audio;
  double pan = 0;
  double gainDb = 0;
  double pitchSemitones = 0;
};

struct ScatterPlan {
  std::vector<ScatterSpawn> spawns;
  SelectionState state;
  bool cooldownOverridden = false;
};

ScatterPlan planScatter(const ScatterConfig& config,
                        const SelectionState& previous = SelectionState{});

// ---------------------------------------------------------------------------
// Timeline transport (mirrors packages/player/src/transport.ts)
// ---------------------------------------------------------------------------

struct TransportEvent {
  double duration = 0;
  std::string startSegmentId;
  std::vector<Segment> segments;
};

struct TransportState {
  std::optional<std::string> segmentId;
  double anchorPosition = 0;
  double anchorClock = 0;
  int pass = 0;
  bool finished = false;
};

enum class TransportObservationType { SegmentEnter, SegmentLoop, SegmentExit, Jump, TimelineEnd, Diagnostic };

struct TransportObservation {
  TransportObservationType type = TransportObservationType::SegmentEnter;
  double at = 0;
  std::string segmentId;
  std::string from;
  std::string to;
  std::string code;
};

struct TransportStep {
  TransportState state;
  std::vector<TransportObservation> observations;
};

TransportState createTransport(const TransportEvent& event, double clock = 0,
                               std::vector<TransportObservation>* observations = nullptr);
TransportStep advanceTransport(const TransportState& state, const TransportEvent& event, double clock);
TransportStep jumpTransport(const TransportState& state, const TransportEvent& event,
                            const std::string& segmentId, double clock);
double transportPosition(const TransportState& state, double clock);
const Segment* findSegment(const TransportEvent& event, const std::string& id);

// ---------------------------------------------------------------------------
// Envelopes (mirrors packages/player/src/envelope.ts)
// ---------------------------------------------------------------------------

double evaluateEnvelope(const Envelope& envelope, double x);

}  // namespace sprout::model

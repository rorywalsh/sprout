#include "model.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>

#include "jsonparse.h"

namespace sprout::model {
namespace {

using Json = wdl_json_element;

const Json* member(const Json* object, const char* name) {
  return object != nullptr ? object->get_item_by_name(name) : nullptr;
}

std::string stringValue(const Json* value, const std::string& fallback = {}) {
  if (value == nullptr) return fallback;
  const char* text = value->get_string_value();
  return text != nullptr ? std::string(text) : fallback;
}

double numberValue(const Json* value, double fallback) {
  if (value == nullptr || value->m_value == nullptr) return fallback;
  return std::atof(value->m_value);
}

int integerValue(const Json* value, int fallback) {
  return static_cast<int>(numberValue(value, static_cast<double>(fallback)));
}

bool boolValue(const Json* value, bool fallback) {
  if (value == nullptr || value->m_value == nullptr) return fallback;
  const std::string text(value->m_value);
  if (text == "true") return true;
  if (text == "false") return false;
  return fallback;
}

int arraySize(const Json* value) {
  if (value == nullptr || !value->is_array()) return 0;
  return value->m_array->GetSize();
}

const Json* arrayItem(const Json* value, int index) {
  if (value == nullptr || !value->is_array()) return nullptr;
  return value->enum_item(index);
}

PlaylistItem parseItem(const Json* value) {
  PlaylistItem item;
  item.id = stringValue(member(value, "id"));
  item.audio = stringValue(member(value, "audio"));
  item.weight = numberValue(member(value, "weight"), 1.0);
  if (member(value, "cooldownSec") != nullptr) {
    item.cooldownSec = numberValue(member(value, "cooldownSec"), 0.0);
  }
  item.gainDb = numberValue(member(value, "gainDb"), 0.0);
  item.pitchSemitones = numberValue(member(value, "pitchSemitones"), 0.0);
  return item;
}

PlaylistMode parseMode(const std::string& text) {
  if (text == "shuffle") return PlaylistMode::Shuffle;
  if (text == "round_robin") return PlaylistMode::RoundRobin;
  if (text == "concurrent") return PlaylistMode::Concurrent;
  return PlaylistMode::Random;
}

Playlist parsePlaylist(const Json* value) {
  Playlist playlist;
  playlist.mode = parseMode(stringValue(member(value, "mode"), "random"));
  playlist.avoidImmediateRepeat = boolValue(member(value, "avoidImmediateRepeat"), true);
  playlist.cooldownSec = numberValue(member(value, "cooldownSec"), 0.0);

  const Json* items = member(value, "items");
  for (int index = 0; index < arraySize(items); index += 1) {
    playlist.items.push_back(parseItem(arrayItem(items, index)));
  }

  return playlist;
}

Scatter parseScatter(const Json* value) {
  Scatter scatter;
  scatter.spawnRate = numberValue(member(value, "spawnRate"), 4.0);
  scatter.spawnRateRandom = numberValue(member(value, "spawnRateRandom"), 0.25);
  scatter.maxSpawnCount = integerValue(member(value, "maxSpawnCount"), 0);
  scatter.maxConcurrent = integerValue(member(value, "maxConcurrent"), 8);
  scatter.avoidImmediateRepeat = boolValue(member(value, "avoidImmediateRepeat"), true);
  scatter.cooldownSec = numberValue(member(value, "cooldownSec"), 0.0);
  scatter.panSpread = numberValue(member(value, "panSpread"), 0.5);
  scatter.gainRandomDb = numberValue(member(value, "gainRandomDb"), 0.0);
  scatter.pitchRandomSemitones = numberValue(member(value, "pitchRandomSemitones"), 0.0);

  const Json* items = member(value, "items");
  for (int index = 0; index < arraySize(items); index += 1) {
    scatter.items.push_back(parseItem(arrayItem(items, index)));
  }

  return scatter;
}

Curve parseCurve(const std::string& text) {
  if (text == "step") return Curve::Step;
  if (text == "smooth") return Curve::Smooth;
  if (text == "exp") return Curve::Exp;
  return Curve::Linear;
}

EnvelopeDomain parseDomain(const std::string& text) {
  if (text == "parameter") return EnvelopeDomain::Parameter;
  if (text == "timeline_seconds") return EnvelopeDomain::TimelineSeconds;
  return EnvelopeDomain::TimelineNormalized;
}

Envelope parseEnvelope(const Json* value) {
  Envelope envelope;
  envelope.enabled = boolValue(member(value, "enabled"), false);
  envelope.domain = parseDomain(stringValue(member(value, "domain"), "timeline_normalized"));

  const Json* points = member(value, "points");
  for (int index = 0; index < arraySize(points); index += 1) {
    const Json* point = arrayItem(points, index);
    EnvelopePoint parsed;
    parsed.x = numberValue(member(point, "x"), 0.0);
    parsed.value = numberValue(member(point, "value"), 0.0);
    parsed.curve = parseCurve(stringValue(member(point, "curve"), "linear"));
    envelope.points.push_back(parsed);
  }

  return envelope;
}

ParameterTarget parseTarget(const Json* value) {
  ParameterTarget target;
  const std::string scope = stringValue(member(value, "scope"), "event");
  if (scope == "bank") target.scope = TargetScope::Bank;
  else if (scope == "layer") target.scope = TargetScope::Layer;
  else if (scope == "group") target.scope = TargetScope::Group;
  else if (scope == "fx") target.scope = TargetScope::Fx;
  else target.scope = TargetScope::Event;

  target.layerId = stringValue(member(value, "layerId"));
  target.groupId = stringValue(member(value, "groupId"));
  target.fxId = stringValue(member(value, "fxId"));
  target.property = stringValue(member(value, "property"));
  target.providerParam = stringValue(member(value, "providerParam"));
  return target;
}

Parameter parseParameter(const Json* value) {
  Parameter parameter;
  parameter.id = stringValue(member(value, "id"));
  parameter.name = stringValue(member(value, "name"));
  parameter.label = stringValue(member(value, "label"));
  parameter.defaultValue = numberValue(member(value, "defaultValue"), 0.0);
  parameter.min = numberValue(member(value, "min"), 0.0);
  parameter.max = numberValue(member(value, "max"), 1.0);

  if (member(value, "target") != nullptr) parameter.target = parseTarget(member(value, "target"));
  if (member(value, "envelope") != nullptr) {
    parameter.envelope = parseEnvelope(member(value, "envelope"));
  }

  return parameter;
}

Layer parseLayer(const Json* value) {
  Layer layer;
  layer.id = stringValue(member(value, "id"));
  layer.name = stringValue(member(value, "name"));
  layer.audio = stringValue(member(value, "audio"));
  layer.groupId = stringValue(member(value, "groupId"));
  layer.startTime = numberValue(member(value, "startTime"), 0.0);
  if (member(value, "duration") != nullptr) {
    layer.duration = numberValue(member(value, "duration"), 0.0);
  }
  layer.gainDb = numberValue(member(value, "gainDb"), 0.0);
  layer.pan = numberValue(member(value, "pan"), 0.0);
  layer.pitchSemitones = numberValue(member(value, "pitchSemitones"), 0.0);
  layer.gainRandomDb = numberValue(member(value, "gainRandomDb"), 0.0);
  layer.pitchRandomSemitones = numberValue(member(value, "pitchRandomSemitones"), 0.0);

  if (member(value, "playlist") != nullptr) layer.playlist = parsePlaylist(member(value, "playlist"));
  if (member(value, "scatter") != nullptr) layer.scatter = parseScatter(member(value, "scatter"));

  return layer;
}

Segment parseSegment(const Json* value) {
  Segment segment;
  segment.id = stringValue(member(value, "id"));
  segment.name = stringValue(member(value, "name"));
  segment.start = numberValue(member(value, "start"), 0.0);
  segment.end = numberValue(member(value, "end"), 0.0);
  segment.loop = boolValue(member(value, "loop"), false);
  return segment;
}

FxProcessor parseFx(const Json* value) {
  FxProcessor fx;
  fx.id = stringValue(member(value, "id"));
  fx.type = stringValue(member(value, "type"));
  fx.bypass = boolValue(member(value, "bypass"), false);
  return fx;
}

Group parseGroup(const Json* value) {
  Group group;
  group.id = stringValue(member(value, "id"));
  group.name = stringValue(member(value, "name"));
  group.gainDb = numberValue(member(value, "gainDb"), 0.0);
  group.pan = numberValue(member(value, "pan"), 0.0);

  const Json* fx = member(value, "fx");
  for (int index = 0; index < arraySize(fx); index += 1) {
    group.fx.push_back(parseFx(arrayItem(fx, index)));
  }

  return group;
}

StealPolicy parseStealPolicy(const std::string& text) {
  if (text == "newest") return StealPolicy::Newest;
  if (text == "quietest") return StealPolicy::Quietest;
  if (text == "reject") return StealPolicy::Reject;
  return StealPolicy::Oldest;
}

Event parseEvent(const Json* value) {
  Event event;
  event.id = stringValue(member(value, "id"));
  event.name = stringValue(member(value, "name"));
  event.type = stringValue(member(value, "type"), "action");
  event.duration = numberValue(member(value, "duration"), 0.0);
  if (member(value, "startSegmentId") != nullptr) {
    event.startSegmentId = stringValue(member(value, "startSegmentId"));
  }
  event.maxVoices = integerValue(member(value, "maxVoices"), 8);
  event.stealPolicy = parseStealPolicy(stringValue(member(value, "stealPolicy"), "oldest"));

  const Json* segments = member(value, "segments");
  for (int index = 0; index < arraySize(segments); index += 1) {
    event.segments.push_back(parseSegment(arrayItem(segments, index)));
  }

  const Json* layers = member(value, "layers");
  for (int index = 0; index < arraySize(layers); index += 1) {
    event.layers.push_back(parseLayer(arrayItem(layers, index)));
  }

  const Json* groups = member(value, "groups");
  for (int index = 0; index < arraySize(groups); index += 1) {
    event.groups.push_back(parseGroup(arrayItem(groups, index)));
  }

  const Json* fx = member(value, "fx");
  for (int index = 0; index < arraySize(fx); index += 1) {
    event.fx.push_back(parseFx(arrayItem(fx, index)));
  }

  const Json* parameters = member(value, "parameters");
  for (int index = 0; index < arraySize(parameters); index += 1) {
    event.parameters.push_back(parseParameter(arrayItem(parameters, index)));
  }

  return event;
}

bool parseBank(const Json* root, Bank& bank, std::string& error) {
  if (root == nullptr || !root->is_object()) {
    error = "bank.json root must be an object";
    return false;
  }

  bank.schemaVersion = stringValue(member(root, "schemaVersion"));
  bank.bankId = stringValue(member(root, "bankId"));
  bank.name = stringValue(member(root, "name"));

  const Json* events = member(root, "events");
  if (events == nullptr || !events->is_array()) {
    error = "bank.json must contain an events array";
    return false;
  }

  for (int index = 0; index < arraySize(events); index += 1) {
    bank.events.push_back(parseEvent(arrayItem(events, index)));
  }

  const Json* parameters = member(root, "parameters");
  for (int index = 0; index < arraySize(parameters); index += 1) {
    bank.parameters.push_back(parseParameter(arrayItem(parameters, index)));
  }

  return true;
}

// ---------------------------------------------------------------------------
// Selection helpers
// ---------------------------------------------------------------------------

double weightOf(const PlaylistItem& item) { return item.weight; }

double cooldownOf(const PlaylistItem& item, double fallback) {
  return item.cooldownSec.has_value() ? *item.cooldownSec : fallback;
}

bool isCooling(const SelectionState& state, const PlaylistItem& item,
               const SelectionRequest& request) {
  const auto found = state.lastStart.find(item.id);
  if (found == state.lastStart.end()) return false;
  return found->second + cooldownOf(item, request.cooldownSec) > request.now;
}

PlaylistItem weightedPick(const std::vector<PlaylistItem>& items, Rng& rng) {
  double total = 0;
  for (const auto& item : items) total += weightOf(item);
  if (total <= 0) return items.front();

  double remaining = rng.next() * total;
  for (const auto& item : items) {
    remaining -= weightOf(item);
    if (remaining < 0) return item;
  }

  return items.back();
}

std::vector<std::string> weightedOrder(const std::vector<PlaylistItem>& items, Rng& rng) {
  std::vector<PlaylistItem> pool = items;
  std::vector<std::string> order;

  while (!pool.empty()) {
    const PlaylistItem picked = weightedPick(pool, rng);
    order.push_back(picked.id);
    pool.erase(std::find_if(pool.begin(), pool.end(),
                            [&](const PlaylistItem& item) { return item.id == picked.id; }));
  }

  return order;
}

struct Eligible {
  std::vector<PlaylistItem> items;
  bool overridden = false;
};

Eligible eligible(const SelectionState& state, const SelectionRequest& request) {
  Eligible result;
  for (const auto& item : *request.items) {
    if (!isCooling(state, item, request)) result.items.push_back(item);
  }

  if (!result.items.empty()) return result;

  result.items = *request.items;
  result.overridden = !result.items.empty();
  return result;
}

std::vector<PlaylistItem> withoutRepeat(const std::vector<PlaylistItem>& items,
                                        const std::optional<std::string>& lastPickId,
                                        bool enabled) {
  if (!enabled || !lastPickId.has_value() || items.size() <= 1) return items;

  std::vector<PlaylistItem> filtered;
  for (const auto& item : items) {
    if (item.id != *lastPickId) filtered.push_back(item);
  }

  return filtered.empty() ? items : filtered;
}

SelectionState withPicks(const SelectionState& state, const std::vector<PlaylistItem>& picks,
                         double now, std::optional<int> roundRobinIndex = std::nullopt) {
  SelectionState next = state;
  for (const auto& pick : picks) next.lastStart[pick.id] = now;
  if (!picks.empty()) next.lastPickId = picks.back().id;
  if (roundRobinIndex.has_value()) next.roundRobinIndex = *roundRobinIndex;
  return next;
}

// ---------------------------------------------------------------------------
// Transport helpers
// ---------------------------------------------------------------------------

const Segment* segmentOf(const TransportEvent& event, const std::optional<std::string>& id) {
  if (!id.has_value()) return nullptr;
  return findSegment(event, *id);
}

TransportStep enter(const Segment& segment, double clock, double position, int pass,
                    std::vector<TransportObservation> observations) {
  TransportState state;
  state.segmentId = segment.id;
  state.anchorPosition = segment.start;
  state.anchorClock = clock - std::max(0.0, position - segment.start);
  state.pass = pass;
  state.finished = false;

  observations.push_back({TransportObservationType::SegmentEnter, clock, segment.id, {}, {}});
  return {state, observations};
}

double interpolate(const EnvelopePoint& left, const EnvelopePoint& right, double x) {
  const double span = right.x - left.x;
  const double t = span <= 0 ? 0 : (x - left.x) / span;

  switch (left.curve) {
    case Curve::Step:
      return left.value;
    case Curve::Smooth: {
      const double smooth = t * t * (3 - 2 * t);
      return left.value + (right.value - left.value) * smooth;
    }
    case Curve::Exp:
      if (left.value <= 0 || right.value <= 0) {
        return left.value + (right.value - left.value) * t;
      }
      return left.value * std::pow(right.value / left.value, t);
    default:
      return left.value + (right.value - left.value) * t;
  }
}

constexpr std::uint32_t kGolden = 0x9e3779b9u;

std::uint32_t rotl(std::uint32_t value, int bits) {
  return (value << bits) | (value >> (32 - bits));
}

double roundMicro(double value) { return std::round(value * 1e6) / 1e6; }

}  // namespace

bool loadBankFile(const std::string& path, Bank& bank, std::string& error) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    error = "could not open " + path;
    return false;
  }

  const std::string content((std::istreambuf_iterator<char>(input)),
                            std::istreambuf_iterator<char>());
  wdl_json_parser parser;
  Json* root = parser.parse(content.data(), static_cast<int>(content.size()));
  if (root == nullptr) {
    error = "bank.json is not valid JSON";
    return false;
  }

  const bool ok = parseBank(root, bank, error);
  parser.dispose_element(root);
  return ok;
}

Rng::Rng(std::uint32_t seed) {
  std::uint32_t state = seed;
  const auto split = [&state]() {
    state += kGolden;
    std::uint32_t value = state;
    value = (value ^ (value >> 16)) * 0x21f0aaadu;
    value = (value ^ (value >> 15)) * 0x735a2d97u;
    return value ^ (value >> 15);
  };

  s0_ = split();
  s1_ = split();
  s2_ = split();
  s3_ = split();
  if ((s0_ | s1_ | s2_ | s3_) == 0) s0_ = 1;
}

double Rng::next() {
  const std::uint32_t result = rotl(s1_ * 5u, 7) * 9u;
  const std::uint32_t shift = s1_ << 9;

  s2_ ^= s0_;
  s3_ ^= s1_;
  s1_ ^= s2_;
  s0_ ^= s3_;
  s2_ ^= shift;
  s3_ = rotl(s3_, 11);

  return static_cast<double>(result) / 4294967296.0;
}

int Rng::integer(int maxExclusive) {
  if (maxExclusive <= 0) return 0;
  return static_cast<int>(next() * maxExclusive);
}

std::uint32_t hashSeed(std::uint32_t seed, const std::string& eventId, const std::string& layerId,
                       int pass) {
  std::uint32_t hash = 0x811c9dc5u;
  const std::string parts[] = {std::to_string(seed), eventId, layerId, std::to_string(pass)};

  for (const std::string& part : parts) {
    for (const char character : part) {
      hash ^= static_cast<unsigned char>(character);
      hash *= 0x01000193u;
    }
    hash ^= 0x2fu;
    hash *= 0x01000193u;
  }

  return hash;
}

SelectionResult selectVariations(const SelectionState& state, const SelectionRequest& request,
                                 Rng& rng) {
  if (request.items == nullptr || request.items->empty()) {
    return {{}, state, false};
  }

  const std::vector<PlaylistItem>& items = *request.items;

  if (request.mode == PlaylistMode::Concurrent) {
    return {items, withPicks(state, items, request.now), false};
  }

  if (request.mode == PlaylistMode::RoundRobin) {
    const int count = static_cast<int>(items.size());
    const int start = ((state.roundRobinIndex % count) + count) % count;

    std::optional<PlaylistItem> picked;
    int pickedIndex = start;

    for (int offset = 0; offset < count; offset += 1) {
      const int index = (start + offset) % count;
      const PlaylistItem& candidate = items[static_cast<std::size_t>(index)];
      if (!isCooling(state, candidate, request)) {
        picked = candidate;
        pickedIndex = index;
        break;
      }
    }

    const bool overridden = !picked.has_value();
    const PlaylistItem choice = picked.has_value() ? *picked : items[static_cast<std::size_t>(start)];
    const int nextIndex = (pickedIndex + 1) % count;

    return {{choice}, withPicks(state, {choice}, request.now, nextIndex), overridden};
  }

  const Eligible available = eligible(state, request);
  const std::vector<PlaylistItem> pool =
      withoutRepeat(available.items, state.lastPickId, request.avoidImmediateRepeat);

  if (request.mode == PlaylistMode::Random) {
    const PlaylistItem choice = weightedPick(pool, rng);
    return {{choice}, withPicks(state, {choice}, request.now), available.overridden};
  }

  std::map<std::string, PlaylistItem> byId;
  for (const auto& item : items) byId[item.id] = item;

  std::vector<std::string> remaining;
  for (const std::string& id : state.shuffleOrder) {
    const auto found = byId.find(id);
    if (found != byId.end() && !isCooling(state, found->second, request)) remaining.push_back(id);
  }

  if (remaining.empty()) {
    remaining = weightedOrder(available.items, rng);
    if (remaining.size() > 1 && state.lastPickId.has_value() &&
        remaining.front() == *state.lastPickId) {
      const std::string first = remaining.front();
      remaining.erase(remaining.begin());
      remaining.push_back(first);
    }
  }

  const std::string id = remaining.front();
  const auto found = byId.find(id);
  const PlaylistItem choice = found != byId.end() ? found->second : weightedPick(pool, rng);

  SelectionState next = withPicks(state, {choice}, request.now);
  next.shuffleOrder = remaining;
  next.shuffleOrder.erase(next.shuffleOrder.begin());
  return {{choice}, next, available.overridden};
}

ScatterPlan planScatter(const ScatterConfig& config, const SelectionState& previous) {
  ScatterPlan plan;
  plan.state = previous;

  if (config.scatter == nullptr) return plan;

  const Scatter& scatter = *config.scatter;
  const double start = std::max(config.layerStart, config.entryTime);
  const double end = config.layerEnd;

  if (config.spawnRate <= 0 || start >= end || scatter.items.empty()) return plan;

  Rng rng(static_cast<std::uint32_t>(
      hashSeed(config.baseSeed, config.eventId, config.layerId, config.pass)));
  const double interval = 1.0 / config.spawnRate;
  const double intervalJitter = scatter.spawnRateRandom;
  const int maxCount = scatter.maxSpawnCount;
  const double panSpread = scatter.panSpread;
  const double gainRandomDb = scatter.gainRandomDb;
  const double pitchRandom = scatter.pitchRandomSemitones;

  SelectionState state = previous;
  double time = start;

  while (maxCount == 0 || static_cast<int>(plan.spawns.size()) < maxCount) {
    const double jitter = (rng.next() * 2 - 1) * intervalJitter * interval;
    time += std::max(0.01, interval + jitter);
    if (time >= end - 1e-9) break;

    const SelectionResult selection =
        selectVariations(state,
                         {&scatter.items, PlaylistMode::Random, scatter.avoidImmediateRepeat,
                          scatter.cooldownSec, time},
                         rng);
    state = selection.state;
    plan.cooldownOverridden = plan.cooldownOverridden || selection.cooldownOverridden;

    if (selection.picks.empty()) break;
    const PlaylistItem& item = selection.picks.front();

    ScatterSpawn spawn;
    spawn.at = roundMicro(time);
    spawn.itemId = item.id;
    spawn.audio = item.audio;
    spawn.pan = (rng.next() * 2 - 1) * panSpread;
    spawn.gainDb = -rng.next() * gainRandomDb;
    spawn.pitchSemitones = (rng.next() * 2 - 1) * pitchRandom;
    plan.spawns.push_back(spawn);
  }

  plan.state = state;
  return plan;
}

const Segment* findSegment(const TransportEvent& event, const std::string& id) {
  for (const auto& segment : event.segments) {
    if (segment.id == id) return &segment;
  }
  return nullptr;
}

double transportPosition(const TransportState& state, double clock) {
  return state.anchorPosition + (clock - state.anchorClock);
}

TransportState createTransport(const TransportEvent& event, double clock,
                               std::vector<TransportObservation>* observations) {
  const Segment* segment = findSegment(event, event.startSegmentId);
  if (segment == nullptr) {
    TransportState state;
    state.finished = true;
    state.anchorClock = clock;
    return state;
  }

  TransportStep step = enter(*segment, clock, segment->start, 0, {});
  if (observations != nullptr) *observations = step.observations;
  return step.state;
}

TransportStep advanceTransport(const TransportState& state, const TransportEvent& event,
                               double clock) {
  if (state.finished) return {state, {}};

  if (!state.segmentId.has_value()) {
    const double position = transportPosition(state, clock);
    const Segment* next = nullptr;
    for (const auto& segment : event.segments) {
      if (segment.start > state.anchorPosition) {
        next = &segment;
        break;
      }
    }

    if (next == nullptr) {
      TransportState finished = state;
      finished.finished = true;
      return {finished, {{TransportObservationType::TimelineEnd, clock, {}, {}, {}}}};
    }

    if (position < next->start) return {state, {}};
    return enter(*next, clock, position, state.pass, {});
  }

  const Segment* segment = segmentOf(event, state.segmentId);
  if (segment == nullptr) {
    TransportState finished = state;
    finished.finished = true;
    return {finished, {}};
  }

  const double position = transportPosition(state, clock);
  if (position < segment->end) return {state, {}};

  if (segment->loop) {
    const double length = segment->end - segment->start;
    if (length <= 0) {
      TransportState finished = state;
      finished.finished = true;
      return {finished, {}};
    }

    const double remainder = std::fmod(position - segment->start, length);
    TransportState next = state;
    next.anchorPosition = segment->start;
    next.anchorClock = clock - remainder;
    next.pass = state.pass + 1;
    return {next, {{TransportObservationType::SegmentLoop, clock, segment->id, {}, {}}}};
  }

  const Segment* next = nullptr;
  for (const auto& candidate : event.segments) {
    if (candidate.start >= segment->end) {
      next = &candidate;
      break;
    }
  }

  if (next != nullptr && next->start <= position) {
    return enter(*next, clock, position, state.pass, {});
  }

  std::vector<TransportObservation> observations = {
      {TransportObservationType::SegmentExit, clock, segment->id, {}, {}}};

  if (next == nullptr) {
    TransportState finished = state;
    finished.segmentId = std::nullopt;
    finished.anchorPosition = position;
    finished.anchorClock = clock;
    finished.finished = true;
    observations.push_back({TransportObservationType::TimelineEnd, clock, {}, {}, {}});
    return {finished, observations};
  }

  TransportState gap = state;
  gap.segmentId = std::nullopt;
  gap.anchorPosition = position;
  gap.anchorClock = clock;
  return {gap, observations};
}

TransportStep jumpTransport(const TransportState& state, const TransportEvent& event,
                            const std::string& segmentId, double clock) {
  const Segment* segment = findSegment(event, segmentId);
  if (segment == nullptr) {
    return {state,
            {{TransportObservationType::Diagnostic, clock, {}, {}, {}, "JMP_UNKNOWN_SEGMENT"}}};
  }

  TransportState next;
  next.segmentId = segment->id;
  next.anchorPosition = segment->start;
  next.anchorClock = clock;
  next.pass = state.pass + 1;
  next.finished = false;

  std::vector<TransportObservation> observations;
  observations.push_back(
      {TransportObservationType::Jump, clock, {}, state.segmentId.value_or(""), segment->id});
  observations.push_back({TransportObservationType::SegmentEnter, clock, segment->id, {}, {}});
  return {next, observations};
}

double evaluateEnvelope(const Envelope& envelope, double x) {
  if (envelope.points.empty()) return 0;

  const EnvelopePoint& first = envelope.points.front();
  if (x <= first.x) return first.value;

  const EnvelopePoint& last = envelope.points.back();
  if (x >= last.x) return last.value;

  for (std::size_t index = 1; index < envelope.points.size(); index += 1) {
    const EnvelopePoint& left = envelope.points[index - 1];
    const EnvelopePoint& right = envelope.points[index];
    if (x <= right.x) return interpolate(left, right, x);
  }

  return last.value;
}

}  // namespace sprout::model

#include <cstdio>
#include <string>
#include <vector>

#include "metadata/metadata.h"

namespace {

using sprout::metadata::BankMetadata;
using sprout::metadata::EventMetadata;
using sprout::metadata::Fields;
using sprout::metadata::Issue;
using sprout::metadata::SegmentMetadata;

int g_failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
      g_failures += 1;                                                          \
    }                                                                           \
  } while (0)

bool contains(const std::vector<Issue>& issues, const std::string& needle) {
  for (const auto& issue : issues) {
    if (issue.message.find(needle) != std::string::npos) return true;
  }
  return false;
}

void testIdRules() {
  using namespace sprout::metadata;

  CHECK(isValidId("01a2360e-5c2d-7680-bdae-097ce7683b90"));
  CHECK(isValidId("evt_step"));
  CHECK(isValidId("A.b-c_d9"));
  CHECK(!isValidId(""));
  CHECK(!isValidId(" leading"));
  CHECK(!isValidId("has space"));
  CHECK(!isValidId("bad:char"));
  CHECK(!isValidId(std::string(129, 'a')));

  CHECK(isValidParameterName("reverbSend"));
  CHECK(isValidParameterName("_gain2"));
  CHECK(!isValidParameterName("2gain"));
  CHECK(!isValidParameterName("gain-db"));
  CHECK(!isValidParameterName(std::string(65, 'a')));

  CHECK(isValidEventType("action"));
  CHECK(isValidEventType("timeline"));
  CHECK(!isValidEventType("Action"));
  CHECK(!isValidEventType(""));

  CHECK(sprout::metadata::normaliseRegionGuid("{ABC-123}") == "ABC-123");
  CHECK(sprout::metadata::regionScopedKey(sprout::metadata::kSegmentIdKey, "ABC-123") ==
        "SPROUT_SEGMENT_ID:ABC-123");

  CHECK(sprout::metadata::isValidSlug("core-sound-2"));
  CHECK(sprout::metadata::isValidSlug("a"));
  CHECK(!sprout::metadata::isValidSlug(""));
  CHECK(!sprout::metadata::isValidSlug("Core"));
  CHECK(!sprout::metadata::isValidSlug("-leading"));
  CHECK(!sprout::metadata::isValidSlug("trailing-"));
  CHECK(!sprout::metadata::isValidSlug("double--hyphen"));
  CHECK(!sprout::metadata::isValidSlug("has space"));
  CHECK(!sprout::metadata::isValidSlug(std::string(65, 'a')));
}

void testBankRoundTrip() {
  BankMetadata bank;
  bank.id = "bank_core";
  bank.name = "Core Sound";
  bank.parameters["reverbSend"] = "-6";
  bank.parameters["intensity"] = "0.5";

  const Fields fields = sprout::metadata::serialise(bank);
  CHECK(fields.size() == 4);
  CHECK(fields.at(sprout::metadata::kBankIdKey) == "bank_core");
  CHECK(fields.at(sprout::metadata::kBankNameKey) == "Core Sound");
  CHECK(fields.at(std::string(sprout::metadata::kBankParameterPrefix) + "reverbSend") ==
        "-6");

  BankMetadata parsed;
  std::vector<Issue> issues;
  sprout::metadata::parseBank(fields, parsed, issues);

  CHECK(issues.empty());
  CHECK(parsed.id == bank.id);
  CHECK(parsed.name == bank.name);
  CHECK(parsed.parameters == bank.parameters);
  CHECK(sprout::metadata::serialise(parsed) == fields);
}

void testEventRoundTrip() {
  EventMetadata event{"evt_footstep", "action"};
  const Fields fields = sprout::metadata::serialise(event);

  EventMetadata parsed;
  std::vector<Issue> issues;
  sprout::metadata::parseEvent(fields, parsed, issues);

  CHECK(issues.empty());
  CHECK(parsed.id == event.id);
  CHECK(parsed.type == event.type);
  CHECK(sprout::metadata::serialise(parsed) == fields);
}

void testEventValidation() {
  Fields badType;
  badType[sprout::metadata::kEventIdKey] = "evt_footstep";
  badType[sprout::metadata::kEventTypeKey] = "Music";

  EventMetadata parsed;
  std::vector<Issue> issues;
  sprout::metadata::parseEvent(badType, parsed, issues);
  CHECK(parsed.type == "Music");
  CHECK(contains(issues, "must be action or timeline"));

  Fields missingType;
  missingType[sprout::metadata::kEventIdKey] = "evt_footstep";
  issues.clear();
  sprout::metadata::parseEvent(missingType, parsed, issues);
  CHECK(parsed.type.empty());
  CHECK(contains(issues, "treating the event as action"));

  Fields missingId;
  missingId[sprout::metadata::kEventTypeKey] = "timeline";
  issues.clear();
  sprout::metadata::parseEvent(missingId, parsed, issues);
  CHECK(contains(issues, "missing or empty SPROUT_EVENT_ID"));
}

void testSegmentRoundTrip() {
  SegmentMetadata segment{"seg_intro", true};
  const Fields fields = sprout::metadata::serialise(segment);
  CHECK(fields.at(sprout::metadata::kSegmentLoopKey) == "1");

  SegmentMetadata parsed;
  std::vector<Issue> issues;
  sprout::metadata::parseSegment(fields, parsed, issues);

  CHECK(issues.empty());
  CHECK(parsed.id == segment.id);
  CHECK(parsed.loop);
  CHECK(sprout::metadata::serialise(parsed) == fields);

  SegmentMetadata notLooping{"seg_bed", false};
  const Fields falseFields = sprout::metadata::serialise(notLooping);
  CHECK(falseFields.at(sprout::metadata::kSegmentLoopKey) == "0");

  issues.clear();
  sprout::metadata::parseSegment(falseFields, parsed, issues);
  CHECK(issues.empty());
  CHECK(!parsed.loop);
}

void testSegmentValidation() {
  Fields badLoop;
  badLoop[sprout::metadata::kSegmentIdKey] = "seg_intro";
  badLoop[sprout::metadata::kSegmentLoopKey] = "yes";

  SegmentMetadata parsed;
  std::vector<Issue> issues;
  sprout::metadata::parseSegment(badLoop, parsed, issues);
  CHECK(contains(issues, "must be 0 or 1"));

  issues.clear();
  sprout::metadata::parseSegment({}, parsed, issues);
  CHECK(contains(issues, "missing or empty SPROUT_SEGMENT_ID"));
}

void testBankValidation() {
  BankMetadata parsed;
  std::vector<Issue> issues;

  Fields missingId;
  missingId[sprout::metadata::kBankNameKey] = "Core";
  sprout::metadata::parseBank(missingId, parsed, issues);
  CHECK(contains(issues, "missing or empty SPROUT_BANK_ID"));

  Fields missingName;
  missingName[sprout::metadata::kBankIdKey] = "bank_core";
  issues.clear();
  sprout::metadata::parseBank(missingName, parsed, issues);
  CHECK(parsed.name.empty());
  CHECK(contains(issues, "missing or empty SPROUT_BANK_NAME"));

  Fields badId;
  badId[sprout::metadata::kBankIdKey] = "bad id";
  badId[sprout::metadata::kBankNameKey] = "Core";
  issues.clear();
  sprout::metadata::parseBank(badId, parsed, issues);
  CHECK(contains(issues, "is not a valid id"));

  Fields badParameter;
  badParameter[sprout::metadata::kBankIdKey] = "bank_core";
  badParameter[sprout::metadata::kBankNameKey] = "Core";
  badParameter[std::string(sprout::metadata::kBankParameterPrefix) + "bad-name"] = "1";
  issues.clear();
  sprout::metadata::parseBank(badParameter, parsed, issues);
  CHECK(contains(issues, "must match [A-Za-z_]"));

  Fields namelessParameter;
  namelessParameter[sprout::metadata::kBankIdKey] = "bank_core";
  namelessParameter[sprout::metadata::kBankNameKey] = "Core";
  namelessParameter[sprout::metadata::kBankParameterPrefix] = "1";
  issues.clear();
  sprout::metadata::parseBank(namelessParameter, parsed, issues);
  CHECK(contains(issues, "key has no parameter name"));
}

void testFxChainRoundTrip() {
  std::vector<sprout::metadata::FxSpec> fx;
  std::vector<Issue> issues;
  CHECK(sprout::metadata::parseFxChain(
      "fx_lp|lowpass|0|cutoffHz=800,q=1.2;"
      "fx_gain|gain|1|gainDb=-3",
      fx, issues));
  CHECK(issues.empty());
  CHECK(fx.size() == 2);
  CHECK(fx[0].id == "fx_lp");
  CHECK(fx[0].type == "lowpass");
  CHECK(!fx[0].bypass);
  CHECK(fx[0].params.at("cutoffHz") == 800);
  CHECK(fx[0].params.at("q") == 1.2);
  CHECK(fx[1].bypass);
  CHECK(fx[1].params.at("gainDb") == -3);

  const std::string serialised = sprout::metadata::serialiseFxChain(fx);
  CHECK(serialised == "fx_lp|lowpass|0|cutoffHz=800,q=1.2;fx_gain|gain|1|gainDb=-3");

  fx.clear();
  issues.clear();
  CHECK(!sprout::metadata::parseFxChain(
      "fx_bad|notatype|0|cutoffHz=800;fx_nonumber|gain|0|gainDb=nope", fx, issues));
  CHECK(contains(issues, "unknown type"));
  CHECK(contains(issues, "is not a number"));
}

void testExtFxChainRoundTrip() {
  using namespace sprout::metadata;

  CHECK(isValidVendorSlug("cabbage"));
  CHECK(isValidVendorSlug("csound"));
  CHECK(isValidVendorSlug("my_vendor2"));
  CHECK(!isValidVendorSlug("Cabbage"));
  CHECK(!isValidVendorSlug("my-vendor"));
  CHECK(!isValidVendorSlug(""));

  std::vector<ExtFxSpec> fx;
  std::vector<Issue> issues;
  CHECK(parseExtFxChain(
      "fx_custom|cabbage|cabbage.sprout-lowpass|0|cutoff=800,resonance=0.5;"
      "fx_other|csound|csound.grain|1|density=12",
      fx, issues));
  CHECK(issues.empty());
  CHECK(fx.size() == 2);
  CHECK(fx[0].id == "fx_custom");
  CHECK(fx[0].vendor == "cabbage");
  CHECK(fx[0].provider == "cabbage.sprout-lowpass");
  CHECK(!fx[0].bypass);
  CHECK(fx[0].params.at("cutoff") == 800);
  CHECK(fx[1].vendor == "csound");
  CHECK(fx[1].bypass);
  CHECK(fx[1].params.at("density") == 12);

  const std::string serialised = serialiseExtFxChain(fx);
  CHECK(serialised ==
        "fx_custom|cabbage|cabbage.sprout-lowpass|0|cutoff=800,resonance=0.5;"
        "fx_other|csound|csound.grain|1|density=12");

  fx.clear();
  issues.clear();
  CHECK(!parseExtFxChain(
      "fx_bad|BadVendor|provider|0|x=1;"
      "fx_bad2|cabbage|bad provider|0|x=1;"
      "fx_bad3|cabbage|provider|0|x=nope",
      fx, issues));
  CHECK(contains(issues, "invalid vendor"));
  CHECK(contains(issues, "invalid provider"));
  CHECK(contains(issues, "is not a number"));
}

}  // namespace

int main() {
  testIdRules();
  testBankRoundTrip();
  testEventRoundTrip();
  testEventValidation();
  testSegmentRoundTrip();
  testSegmentValidation();
  testBankValidation();
  testFxChainRoundTrip();
  testExtFxChainRoundTrip();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d metadata check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("metadata tests passed\n");
  return 0;
}

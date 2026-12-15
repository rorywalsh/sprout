#include <cstdio>
#include <map>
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

void testBankParameterSpecs() {
  using namespace sprout::metadata;

  Fields fields;
  fields[kBankIdKey] = "bank_core";
  fields[kBankNameKey] = "Core";
  fields[kParamsKey] =
      "id=par_reverb,name=reverbSend,min=0,max=1,default=0.2,"
      "scope=bank,property=reverbSend";

  BankMetadata parsed;
  std::vector<Issue> issues;
  parseBank(fields, parsed, issues);

  CHECK(issues.empty());
  // SPROUT_PARAMS must not be mistaken for a legacy SPROUT_PARAM_<name> key.
  CHECK(parsed.parameters.empty());
  CHECK(parsed.parameterSpecs.size() == 1);
  CHECK(parsed.parameterSpecs[0].name == "reverbSend");
  CHECK(serialise(parsed).at(kParamsKey) == fields.at(kParamsKey));
}

void testEventRoundTrip() {
  EventMetadata event{"evt_footstep", "action"};
  sprout::metadata::ParameterSpec pitch;
  pitch.id = "par_pitch";
  pitch.name = "pitch";
  pitch.min = 0;
  pitch.max = 1;
  pitch.defaultValue = 0.5;
  pitch.hasTarget = true;
  pitch.target.scope = "layer";
  pitch.target.layerId = "lyr_donkey";
  pitch.target.providerParam = "pitch";
  event.parameters.push_back(pitch);

  const Fields fields = sprout::metadata::serialise(event);
  CHECK(fields.count(sprout::metadata::kParamsKey) == 1);

  EventMetadata parsed;
  std::vector<Issue> issues;
  sprout::metadata::parseEvent(fields, parsed, issues);

  CHECK(issues.empty());
  CHECK(parsed.id == event.id);
  CHECK(parsed.type == event.type);
  CHECK(parsed.parameters.size() == 1);
  CHECK(parsed.parameters[0].target.providerParam == "pitch");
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

  // Recover a chain written by an older build that lost the FX id.
  const std::string broken = "|lowpass|0|cutoffHz=800";
  fx.clear();
  issues.clear();
  CHECK(!sprout::metadata::parseFxChain(broken, fx, issues));
  const std::string repaired = sprout::metadata::repairMissingFxIds(broken);
  CHECK(repaired != broken);
  CHECK(repaired.front() != '|');
  fx.clear();
  issues.clear();
  CHECK(sprout::metadata::parseFxChain(repaired, fx, issues));
  CHECK(issues.empty());
  CHECK(fx.size() == 1);
  CHECK(fx[0].type == "lowpass");
}

void testParameterRoundTrip() {
  using namespace sprout::metadata;

  std::vector<ParameterSpec> parameters;

  ParameterSpec drive;
  drive.id = "par_tape_drive";
  drive.name = "tape_drive";
  drive.label = "Tape Drive";
  drive.min = 0;
  drive.max = 1;
  drive.defaultValue = 0.4;
  drive.hasTarget = true;
  drive.target.scope = "fx";
  drive.target.groupId = "grp_master";
  drive.target.fxId = "fx_tape";
  drive.target.providerParam = "drive";
  parameters.push_back(drive);

  ParameterSpec pitch;
  pitch.id = "par_donkey_pitch";
  pitch.name = "donkey_pitch";
  pitch.min = 0.1;
  pitch.max = 0.9;
  pitch.defaultValue = 0.5;
  pitch.hasTarget = true;
  pitch.target.scope = "layer";
  pitch.target.layerId = "lyr_donkey";
  pitch.target.providerParam = "pitch";
  parameters.push_back(pitch);

  ParameterSpec gain;
  gain.id = "par_event_gain";
  gain.name = "event_gain";
  gain.min = -24;
  gain.max = 6;
  gain.defaultValue = 0;
  gain.hasTarget = true;
  gain.target.scope = "event";
  gain.target.property = "gainDb";
  parameters.push_back(gain);

  ParameterSpec spare;
  spare.id = "par_spare";
  spare.name = "spare";
  spare.min = 0;
  spare.max = 1;
  spare.defaultValue = 0.5;
  parameters.push_back(spare);

  const std::string spec = serialiseParameters(parameters);
  CHECK(spec.find("id=par_tape_drive,name=tape_drive,min=0,max=1,default=0.4") !=
        std::string::npos);
  CHECK(spec.find("label=Tape Drive") != std::string::npos);
  CHECK(spec.find("scope=fx,groupId=grp_master,fxId=fx_tape") !=
        std::string::npos);
  CHECK(spec.find("providerParam=drive") != std::string::npos);
  CHECK(spec.find("property=gainDb") != std::string::npos);

  std::vector<ParameterSpec> parsed;
  std::vector<Issue> issues;
  CHECK(parseParameters(spec, parsed, issues));
  CHECK(issues.empty());
  CHECK(parsed.size() == 4);
  CHECK(serialiseParameters(parsed) == spec);
  CHECK(parsed[0].label == "Tape Drive");
  CHECK(parsed[0].hasTarget);
  CHECK(parsed[0].target.providerParam == "drive");
  CHECK(parsed[0].target.fxId == "fx_tape");
  CHECK(parsed[1].target.layerId == "lyr_donkey");
  CHECK(parsed[2].target.property == "gainDb");
  CHECK(!parsed[3].hasTarget);
  CHECK(parameterTargetKey(parsed[0]) ==
        "fx||grp_master|fx_tape|providerParam:drive");
}

void testParameterValidation() {
  using namespace sprout::metadata;

  const auto parse = [](const std::string& spec, std::vector<ParameterSpec>& out,
                        std::vector<Issue>& issues) {
    return parseParameters(spec, out, issues);
  };
  std::vector<ParameterSpec> parsed;
  std::vector<Issue> issues;

  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5;"
               "id=b,name=foo,min=0,max=1,default=0.5",
               parsed, issues));
  CHECK(contains(issues, "name is used by more than one parameter"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,"
               "scope=event,property=gainDb;"
               "id=b,name=bar,min=0,max=1,default=0.5,"
               "scope=event,property=gainDb",
               parsed, issues));
  CHECK(contains(issues, "target is driven by more than one parameter"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=2,max=1,default=1", parsed, issues));
  CHECK(contains(issues, "is greater than max"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=2", parsed, issues));
  CHECK(contains(issues, "must lie between min and max"));

  issues.clear();
  CHECK(!parse("id=a,name=2foo,min=0,max=1,default=0.5", parsed, issues));
  CHECK(contains(issues, "must match [A-Za-z_]"));

  issues.clear();
  CHECK(!parse("name=foo,min=0,max=1,default=0.5", parsed, issues));
  CHECK(contains(issues, "missing \"id\""));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=event,"
               "property=gainDb,providerParam=drive",
               parsed, issues));
  CHECK(contains(issues, "exactly one of \"property\" and \"providerParam\""));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=event,"
               "providerParam=drive",
               parsed, issues));
  CHECK(contains(issues, "providerParam is only valid for layer or fx"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=2,default=1,scope=layer,"
               "layerId=lyr,providerParam=drive",
               parsed, issues));
  CHECK(contains(issues, "providerParam range must stay within 0..1"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=event,"
               "property=spawnRate",
               parsed, issues));
  CHECK(contains(issues, "is not valid for scope"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=-200,max=0,default=0,scope=event,"
               "property=gainDb",
               parsed, issues));
  CHECK(contains(issues, "exceeds the legal range"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=layer,"
               "property=gainDb",
               parsed, issues));
  CHECK(contains(issues, "layer target needs \"layerId\""));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=fx,"
               "fxId=fx1,providerParam=drive",
               parsed, issues));
  CHECK(contains(issues, "fx target needs \"groupId\""));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=bank,"
               "groupId=grp,property=reverbSend",
               parsed, issues));
  CHECK(contains(issues, "does not accept an owner id"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,colour=red", parsed,
               issues));
  CHECK(contains(issues, "unknown field"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=abc,max=1,default=0.5", parsed, issues));
  CHECK(contains(issues, "is not a number"));

  issues.clear();
  CHECK(!parse("id=a,name=foo,min=0,max=1,default=0.5,scope=fx,fxId=fx1,"
               "providerParam=drive,label=",
               parsed, issues));
  CHECK(contains(issues, "empty value"));
}

void testProviderParameterValidation() {
  using namespace sprout::metadata;

  std::vector<ParameterSpec> parameters;
  const auto add = [&parameters](const char* name, const char* scope,
                                 const char* owner, const char* providerParam) {
    ParameterSpec parameter;
    parameter.id = std::string("par_") + name;
    parameter.name = name;
    parameter.min = 0;
    parameter.max = 1;
    parameter.defaultValue = 0.5;
    parameter.hasTarget = true;
    parameter.target.scope = scope;
    parameter.target.providerParam = providerParam;
    if (std::string(scope) == "fx") {
      parameter.target.groupId = "grp_master";
      parameter.target.fxId = owner;
    } else {
      parameter.target.layerId = owner;
    }
    parameters.push_back(parameter);
  };

  add("drive", "fx", "fx_tape", "drive");
  add("wobble", "fx", "fx_tape", "wobble");
  add("ghost", "fx", "fx_ghost", "amount");
  add("pitch", "layer", "lyr_donkey", "pitch");
  add("unresolved", "fx", "fx_missing", "amount");

  ProviderCatalog catalog;
  catalog.parameters["acme.tape"] = {"drive", "tone"};
  catalog.parameters["cats.donkey"] = {"pitch", "rasp"};

  ParameterProviderMapping mapping;
  mapping.fxProviders["fx_tape"] = "acme.tape";
  mapping.fxProviders["fx_ghost"] = "ghost.effect";
  mapping.layerProviders["lyr_donkey"] = "cats.donkey";

  std::vector<Issue> issues;
  validateParameterProviders(parameters, mapping, catalog, issues);

  CHECK(issues.size() == 3);
  CHECK(contains(issues, "does not declare parameter \"wobble\""));
  CHECK(contains(issues, "provider \"ghost.effect\" is not in the provider registry"));
  CHECK(contains(issues, "no provider is registered for fx \"fx_missing\""));
  CHECK(!contains(issues, "parameter \"drive\""));
  CHECK(!contains(issues, "parameter \"pitch\""));
  for (const auto& issue : issues) CHECK(issue.key == kParamsKey);
}

void testPlaylistGroupsRoundTrip() {
  using namespace sprout::metadata;

  CHECK(isValidVariationGroupName("gravel"));
  CHECK(isValidVariationGroupName("concrete-2"));
  CHECK(isValidVariationGroupName("Wood_Dry"));
  CHECK(!isValidVariationGroupName(""));
  CHECK(!isValidVariationGroupName("-bad"));
  CHECK(!isValidVariationGroupName("has space"));
  CHECK(!isValidVariationGroupName(std::string(65, 'a')));

  std::map<int, std::string> groups;
  std::vector<Issue> issues;
  CHECK(parsePlaylistGroups("0=gravel;2=concrete;3=wood", groups, issues));
  CHECK(issues.empty());
  CHECK(groups.size() == 3);
  CHECK(groups.at(0) == "gravel");
  CHECK(groups.at(2) == "concrete");
  CHECK(serialisePlaylistGroups(groups) == "0=gravel;2=concrete;3=wood");

  CHECK(!parsePlaylistGroups("x=gravel;1=bad group;3", groups, issues));
  CHECK(contains(issues, "must be a non-negative integer"));
  CHECK(contains(issues, "not a valid variation group name"));
  CHECK(contains(issues, "must be lane=group"));

  std::vector<std::string> names;
  issues.clear();
  CHECK(parseVariationGroupNames("gravel;concrete;wood;gravel", names, issues));
  CHECK(issues.empty());
  CHECK(names.size() == 3);
  CHECK(names[0] == "gravel");
  CHECK(names[2] == "wood");
  CHECK(serialiseVariationGroupNames(names) == "gravel;concrete;wood");
  CHECK(!parseVariationGroupNames("gravel;bad group", names, issues));
  CHECK(contains(issues, "not a valid variation group name"));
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
  testBankParameterSpecs();
  testEventRoundTrip();
  testEventValidation();
  testSegmentRoundTrip();
  testSegmentValidation();
  testBankValidation();
  testFxChainRoundTrip();
  testExtFxChainRoundTrip();
  testParameterRoundTrip();
  testParameterValidation();
  testProviderParameterValidation();
  testPlaylistGroupsRoundTrip();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d metadata check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("metadata tests passed\n");
  return 0;
}

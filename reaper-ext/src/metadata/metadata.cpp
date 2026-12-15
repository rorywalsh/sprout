#include "metadata/metadata.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <set>
#include <sstream>
#include <utility>

namespace sprout::metadata {
namespace {

bool isDigit(char value) { return value >= '0' && value <= '9'; }
bool isLower(char value) { return value >= 'a' && value <= 'z'; }
bool isUpper(char value) { return value >= 'A' && value <= 'Z'; }
bool isAlpha(char value) { return isLower(value) || isUpper(value); }
bool isAlphaNumeric(char value) { return isAlpha(value) || isDigit(value); }

const std::string* find(const Fields& fields, const char* key) {
  const auto entry = fields.find(key);
  return entry == fields.end() ? nullptr : &entry->second;
}

void report(std::vector<Issue>& issues, Severity severity, const std::string& key,
            std::string message) {
  issues.push_back({severity, key, std::move(message)});
}

bool startsWith(const std::string& value, const char* prefix) {
  const std::string prefixText(prefix);
  return value.size() >= prefixText.size() &&
         value.compare(0, prefixText.size(), prefixText) == 0;
}

}  // namespace

bool isValidId(const std::string& value) {
  if (value.empty() || value.size() > 128) return false;
  if (!isAlphaNumeric(value.front())) return false;

  for (const char character : value) {
    if (!isAlphaNumeric(character) && character != '.' && character != '_' &&
        character != '-') {
      return false;
    }
  }
  return true;
}

bool isValidParameterName(const std::string& value) {
  if (value.empty() || value.size() > 64) return false;
  if (!isAlpha(value.front()) && value.front() != '_') return false;

  for (const char character : value) {
    if (!isAlphaNumeric(character) && character != '_') return false;
  }
  return true;
}

bool isValidVariationGroupName(const std::string& value) {
  if (value.empty() || value.size() > 64) return false;
  if (!isAlphaNumeric(value.front())) return false;
  for (const char character : value) {
    if (!isAlphaNumeric(character) && character != '.' && character != '_' &&
        character != '-') {
      return false;
    }
  }
  return true;
}

bool parsePlaylistGroups(const std::string& spec,
                         std::map<int, std::string>& groups,
                         std::vector<Issue>& issues) {
  groups.clear();
  if (spec.empty()) return true;

  bool ok = true;
  std::size_t start = 0;
  while (start <= spec.size()) {
    const std::size_t end = spec.find(';', start);
    const std::string record =
        spec.substr(start, end == std::string::npos ? std::string::npos : end - start);
    start = end == std::string::npos ? spec.size() + 1 : end + 1;
    if (record.empty()) continue;

    const std::size_t separator = record.find('=');
    if (separator == std::string::npos || separator == 0) {
      report(issues, Severity::Error, kPlaylistGroupsKey,
             "record \"" + record + "\" must be lane=group");
      ok = false;
      continue;
    }
    const std::string laneText = record.substr(0, separator);
    const std::string group = record.substr(separator + 1);
    if (laneText.empty() ||
        !std::all_of(laneText.begin(), laneText.end(),
                     [](char character) { return isDigit(character); })) {
      report(issues, Severity::Error, kPlaylistGroupsKey,
             "lane \"" + laneText + "\" must be a non-negative integer");
      ok = false;
      continue;
    }
    if (!isValidVariationGroupName(group)) {
      report(issues, Severity::Error, kPlaylistGroupsKey,
             "group \"" + group + "\" is not a valid variation group name");
      ok = false;
      continue;
    }
    groups[std::atoi(laneText.c_str())] = group;
  }
  return ok;
}

std::string serialisePlaylistGroups(const std::map<int, std::string>& groups) {
  std::ostringstream out;
  bool first = true;
  for (const auto& entry : groups) {
    if (entry.first < 0 || entry.second.empty()) continue;
    if (!first) out << ';';
    first = false;
    out << entry.first << '=' << entry.second;
  }
  return out.str();
}

bool parseVariationGroupNames(const std::string& spec,
                              std::vector<std::string>& names,
                              std::vector<Issue>& issues) {
  names.clear();
  if (spec.empty()) return true;
  bool ok = true;
  std::size_t start = 0;
  while (start <= spec.size()) {
    const std::size_t end = spec.find(';', start);
    const std::string name =
        spec.substr(start, end == std::string::npos ? std::string::npos : end - start);
    start = end == std::string::npos ? spec.size() + 1 : end + 1;
    if (name.empty()) continue;
    if (!isValidVariationGroupName(name)) {
      report(issues, Severity::Error, kPlaylistGroupNamesKey,
             "group \"" + name + "\" is not a valid variation group name");
      ok = false;
      continue;
    }
    if (std::find(names.begin(), names.end(), name) == names.end()) {
      names.push_back(name);
    }
  }
  return ok;
}

std::string serialiseVariationGroupNames(const std::vector<std::string>& names) {
  std::ostringstream out;
  bool first = true;
  std::set<std::string> seen;
  for (const std::string& name : names) {
    if (!isValidVariationGroupName(name) || !seen.insert(name).second) continue;
    if (!first) out << ';';
    first = false;
    out << name;
  }
  return out.str();
}

bool isValidEventType(const std::string& value) {
  return value == "action" || value == "timeline";
}

bool isValidSlug(const std::string& value) {
  if (value.empty() || value.size() > 64) return false;
  if (value.front() == '-' || value.back() == '-') return false;

  for (std::size_t index = 0; index < value.size(); index += 1) {
    const char character = value[index];
    if (character == '-') {
      if (index > 0 && value[index - 1] == '-') return false;
      continue;
    }
    if (!isLower(character) && !isDigit(character)) return false;
  }
  return true;
}

std::string normaliseGuid(const std::string& guid) {
  std::string normalised;
  normalised.reserve(guid.size());
  for (const char character : guid) {
    if (character != '{' && character != '}') normalised.push_back(character);
  }
  return normalised;
}

std::string normaliseRegionGuid(const std::string& guid) { return normaliseGuid(guid); }

std::string regionScopedKey(const char* key, const std::string& regionGuid) {
  return std::string(key) + ":" + regionGuid;
}

bool isKnownFxType(const std::string& type) {
  return type == "gain" || type == "lowpass" || type == "highpass" ||
         type == "bandpass" || type == "peaking" || type == "lowshelf" ||
         type == "highshelf" || type == "compressor" || type == "delay";
}

namespace {
std::vector<std::string> splitPreserve(const std::string& value, char delimiter) {
  std::vector<std::string> parts;
  std::string current;
  for (const char character : value) {
    if (character == delimiter) {
      parts.push_back(current);
      current.clear();
    } else {
      current.push_back(character);
    }
  }
  parts.push_back(current);
  return parts;
}

std::string numberText(double value) {
  std::ostringstream out;
  out << std::setprecision(9) << value;
  return out.str();
}
}  // namespace

bool parseFxChain(const std::string& spec, std::vector<FxSpec>& fx,
                  std::vector<Issue>& issues) {
  fx.clear();
  if (spec.empty()) return true;

  bool ok = true;
  for (const std::string& token : splitPreserve(spec, ';')) {
    if (token.empty()) continue;

    std::vector<std::string> fields;
    std::string current;
    for (const char character : token) {
      if (character == '|' && fields.size() < 3) {
        fields.push_back(current);
        current.clear();
      } else {
        current.push_back(character);
      }
    }
    fields.push_back(current);

    if (fields.size() != 4) {
      report(issues, Severity::Error, kFxKey,
             std::string(kFxKey) + " processor \"" + token +
                 "\" must be id|type|bypass|params");
      ok = false;
      continue;
    }

    FxSpec parsed;
    parsed.id = fields[0];
    parsed.type = fields[1];
    if (!isValidId(parsed.id)) {
      report(issues, Severity::Error, kFxKey,
             "FX id \"" + parsed.id + "\" is not a valid id");
      ok = false;
      continue;
    }
    if (!isKnownFxType(parsed.type)) {
      report(issues, Severity::Error, kFxKey,
             "FX \"" + parsed.id + "\" has unknown type \"" + parsed.type + "\"");
      ok = false;
      continue;
    }
    parsed.bypass = fields[2] == "1" || fields[2] == "true" || fields[2] == "yes";

    for (const std::string& pair : splitPreserve(fields[3], ',')) {
      if (pair.empty()) continue;
      const std::size_t equals = pair.find('=');
      if (equals == std::string::npos || equals == 0) {
        report(issues, Severity::Error, kFxKey,
               "FX \"" + parsed.id + "\" param \"" + pair + "\" must be name=value");
        ok = false;
        continue;
      }
      const std::string name = pair.substr(0, equals);
      const std::string text = pair.substr(equals + 1);
      char* end = nullptr;
      const double value = std::strtod(text.c_str(), &end);
      if (end == text.c_str() || *end != '\0' || !std::isfinite(value)) {
        report(issues, Severity::Error, kFxKey,
               "FX \"" + parsed.id + "\" param \"" + name + "\" value \"" + text +
                   "\" is not a number");
        ok = false;
        continue;
      }
      parsed.params[name] = value;
    }

    fx.push_back(parsed);
  }

  return ok;
}

std::string serialiseFxChain(const std::vector<FxSpec>& fx) {
  std::string text;
  for (const FxSpec& processor : fx) {
    if (!text.empty()) text.push_back(';');
    text += processor.id;
    text.push_back('|');
    text += processor.type;
    text.push_back('|');
    text += processor.bypass ? "1" : "0";
    text.push_back('|');
    bool firstParam = true;
    for (const auto& param : processor.params) {
      if (!firstParam) text.push_back(',');
      firstParam = false;
      text += param.first;
      text.push_back('=');
      text += numberText(param.second);
    }
  }
  return text;
}

std::string repairMissingFxIds(const std::string& spec) {
  std::string repaired;
  std::size_t index = 0;
  for (const std::string& token : splitPreserve(spec, ';')) {
    if (!repaired.empty()) repaired.push_back(';');
    if (token.size() > 1 && token.front() == '|') {
      std::uint64_t hash = 1469598103934665603ULL;
      for (const unsigned char character : token) {
        hash ^= character;
        hash *= 1099511628211ULL;
      }
      std::ostringstream id;
      id << "fx_recovered_" << std::hex << hash << '_' << index;
      repaired += id.str();
    }
    repaired += token;
    index += 1;
  }
  return repaired;
}

bool isValidVendorSlug(const std::string& value) {
  if (value.empty()) return false;
  if (!isLower(value.front())) return false;
  for (const char character : value) {
    if (!isLower(character) && !isDigit(character) && character != '_') return false;
  }
  return true;
}

bool parseExtFxChain(const std::string& spec, std::vector<ExtFxSpec>& fx,
                     std::vector<Issue>& issues) {
  fx.clear();
  if (spec.empty()) return true;

  bool ok = true;
  for (const std::string& token : splitPreserve(spec, ';')) {
    if (token.empty()) continue;

    std::vector<std::string> fields;
    std::string current;
    for (const char character : token) {
      if (character == '|' && fields.size() < 4) {
        fields.push_back(current);
        current.clear();
      } else {
        current.push_back(character);
      }
    }
    fields.push_back(current);

    if (fields.size() != 5) {
      report(issues, Severity::Error, kExtFxKey,
             std::string(kExtFxKey) + " processor \"" + token +
                 "\" must be id|vendor|provider|bypass|params");
      ok = false;
      continue;
    }

    ExtFxSpec parsed;
    parsed.id = fields[0];
    parsed.vendor = fields[1];
    parsed.provider = fields[2];
    if (!isValidId(parsed.id)) {
      report(issues, Severity::Error, kExtFxKey,
             "extension FX id \"" + parsed.id + "\" is not a valid id");
      ok = false;
      continue;
    }
    if (!isValidVendorSlug(parsed.vendor)) {
      report(issues, Severity::Error, kExtFxKey,
             "extension FX \"" + parsed.id + "\" has invalid vendor \"" +
                 parsed.vendor + "\"");
      ok = false;
      continue;
    }
    if (!isValidId(parsed.provider)) {
      report(issues, Severity::Error, kExtFxKey,
             "extension FX \"" + parsed.id + "\" has invalid provider \"" +
                 parsed.provider + "\"");
      ok = false;
      continue;
    }
    parsed.bypass = fields[3] == "1" || fields[3] == "true" || fields[3] == "yes";

    for (const std::string& pair : splitPreserve(fields[4], ',')) {
      if (pair.empty()) continue;
      const std::size_t equals = pair.find('=');
      if (equals == std::string::npos || equals == 0) {
        report(issues, Severity::Error, kExtFxKey,
               "extension FX \"" + parsed.id + "\" param \"" + pair +
                   "\" must be name=value");
        ok = false;
        continue;
      }
      const std::string name = pair.substr(0, equals);
      const std::string text = pair.substr(equals + 1);
      char* end = nullptr;
      const double value = std::strtod(text.c_str(), &end);
      if (end == text.c_str() || *end != '\0' || !std::isfinite(value)) {
        report(issues, Severity::Error, kExtFxKey,
               "extension FX \"" + parsed.id + "\" param \"" + name + "\" value \"" +
                   text + "\" is not a number");
        ok = false;
        continue;
      }
      parsed.params[name] = value;
    }

    fx.push_back(parsed);
  }

  return ok;
}

std::string serialiseExtFxChain(const std::vector<ExtFxSpec>& fx) {
  std::string text;
  for (const ExtFxSpec& processor : fx) {
    if (!text.empty()) text.push_back(';');
    text += processor.id;
    text.push_back('|');
    text += processor.vendor;
    text.push_back('|');
    text += processor.provider;
    text.push_back('|');
    text += processor.bypass ? "1" : "0";
    text.push_back('|');
    bool firstParam = true;
    for (const auto& param : processor.params) {
      if (!firstParam) text.push_back(',');
      firstParam = false;
      text += param.first;
      text.push_back('=');
      text += numberText(param.second);
    }
  }
  return text;
}

bool isValidPropertyName(const std::string& value) {
  return isValidParameterName(value);
}

bool propertyRange(const std::string& scope, const std::string& property,
                   double& min, double& max) {
  if (scope == "event") {
    if (property == "gainDb") {
      min = -96;
      max = 24;
      return true;
    }
    if (property == "pan") {
      min = -1;
      max = 1;
      return true;
    }
    if (property == "pitchSemitones") {
      min = -48;
      max = 48;
      return true;
    }
    return false;
  }
  if (scope == "layer") {
    if (property == "gainDb") {
      min = -96;
      max = 24;
      return true;
    }
    if (property == "pan") {
      min = -1;
      max = 1;
      return true;
    }
    if (property == "pitchSemitones") {
      min = -48;
      max = 48;
      return true;
    }
    if (property == "spawnRate") {
      min = 0;
      max = 50;
      return true;
    }
    return false;
  }
  if (scope == "group") {
    if (property == "gainDb") {
      min = -96;
      max = 24;
      return true;
    }
    if (property == "pan") {
      min = -1;
      max = 1;
      return true;
    }
    return false;
  }
  if (scope == "bank" && property == "reverbSend") {
    min = 0;
    max = 1;
    return true;
  }
  return false;
}

std::string parameterTargetKey(const ParameterSpec& parameter) {
  if (!parameter.hasTarget) return {};
  const ParameterTarget& target = parameter.target;
  const std::string binding =
      target.property.empty() ? "providerParam:" + target.providerParam
                              : "property:" + target.property;
  return target.scope + "|" + target.layerId + "|" + target.groupId + "|" +
         target.fxId + "|" + binding;
}

namespace {

std::string trim(const std::string& value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

bool parseNumber(const std::string& text, double& value) {
  char* end = nullptr;
  value = std::strtod(text.c_str(), &end);
  return end != text.c_str() && *end == '\0' && std::isfinite(value);
}

std::string parameterLabel(const ParameterSpec& parameter, std::size_t index) {
  const std::string rendered =
      parameter.name.empty() ? parameter.id : parameter.name;
  return "parameter #" + std::to_string(index) +
         (rendered.empty() ? std::string() : " \"" + rendered + "\"");
}

}  // namespace

bool parseParameters(const std::string& spec, std::vector<ParameterSpec>& parameters,
                     std::vector<Issue>& issues) {
  parameters.clear();
  if (spec.empty()) return true;

  bool ok = true;
  std::set<std::string> names;
  std::set<std::string> targets;
  std::size_t index = 0;

  for (const std::string& rawToken : splitPreserve(spec, ';')) {
    index += 1;
    const std::string token = trim(rawToken);
    if (token.empty()) continue;

    std::map<std::string, std::string> fields;
    bool recordOk = true;

    for (const std::string& rawPair : splitPreserve(token, ',')) {
      const std::string pair = trim(rawPair);
      if (pair.empty()) continue;
      const std::size_t equals = pair.find('=');
      if (equals == std::string::npos || equals == 0) {
        report(issues, Severity::Error, kParamsKey,
               "parameter #" + std::to_string(index) + " field \"" + pair +
                   "\" must be key=value");
        recordOk = false;
        continue;
      }
      const std::string key = trim(pair.substr(0, equals));
      const std::string value = trim(pair.substr(equals + 1));
      if (key.empty() || value.empty()) {
        report(issues, Severity::Error, kParamsKey,
               "parameter #" + std::to_string(index) + " has an empty " +
                   (key.empty() ? std::string("field name") : "value for \"" + key + "\""));
        recordOk = false;
        continue;
      }
      if (!fields.emplace(key, value).second) {
        report(issues, Severity::Error, kParamsKey,
               "parameter #" + std::to_string(index) + " repeats field \"" +
                   key + "\"");
        recordOk = false;
      }
    }

    ParameterSpec parameter;
    const auto field = [&fields](const char* key) -> const std::string* {
      const auto entry = fields.find(key);
      return entry == fields.end() ? nullptr : &entry->second;
    };
    const auto required = [&fields, &issues, &recordOk, &index](const char* key,
                                                                std::string& out) {
      const auto entry = fields.find(key);
      if (entry == fields.end()) {
        report(issues, Severity::Error, kParamsKey,
               "parameter #" + std::to_string(index) + " is missing \"" + key +
                   "\"");
        recordOk = false;
        return false;
      }
      out = entry->second;
      return true;
    };

    required("id", parameter.id);
    required("name", parameter.name);

    std::string minText;
    std::string maxText;
    std::string defaultText;
    const bool haveMin = required("min", minText);
    const bool haveMax = required("max", maxText);
    const bool haveDefault = required("default", defaultText);

    if (const std::string* label = field("label")) parameter.label = *label;

    if (haveMin && !parseNumber(minText, parameter.min)) {
      report(issues, Severity::Error, kParamsKey,
             parameterLabel(parameter, index) + " min \"" + minText +
                 "\" is not a number");
      recordOk = false;
    }
    if (haveMax && !parseNumber(maxText, parameter.max)) {
      report(issues, Severity::Error, kParamsKey,
             parameterLabel(parameter, index) + " max \"" + maxText +
                 "\" is not a number");
      recordOk = false;
    }
    if (haveDefault && !parseNumber(defaultText, parameter.defaultValue)) {
      report(issues, Severity::Error, kParamsKey,
             parameterLabel(parameter, index) + " default \"" + defaultText +
                 "\" is not a number");
      recordOk = false;
    }

    static const std::set<std::string> kKnownFields = {
        "id",   "name",   "label",   "min",     "max",
        "default", "scope", "layerId", "groupId", "fxId",
        "property", "providerParam"};
    for (const auto& entry : fields) {
      if (kKnownFields.count(entry.first) == 0) {
        report(issues, Severity::Error, kParamsKey,
               parameterLabel(parameter, index) + " has unknown field \"" +
                   entry.first + "\"");
        recordOk = false;
      }
    }

    if (!parameter.id.empty() && !isValidId(parameter.id)) {
      report(issues, Severity::Error, kParamsKey,
             "parameter id \"" + parameter.id + "\" is not a valid id");
      recordOk = false;
    }
    if (!parameter.name.empty() && !isValidParameterName(parameter.name)) {
      report(issues, Severity::Error, kParamsKey,
             "parameter name \"" + parameter.name +
                 "\" must match [A-Za-z_][A-Za-z0-9_]{0,63}");
      recordOk = false;
    }

    if (haveMin && haveMax && parameter.min > parameter.max) {
      report(issues, Severity::Error, kParamsKey,
             parameterLabel(parameter, index) + " min " +
                 numberText(parameter.min) + " is greater than max " +
                 numberText(parameter.max));
      recordOk = false;
    }
    if (haveMin && haveMax && haveDefault &&
        (parameter.defaultValue < parameter.min ||
         parameter.defaultValue > parameter.max)) {
      report(issues, Severity::Error, kParamsKey,
             parameterLabel(parameter, index) + " default " +
                 numberText(parameter.defaultValue) +
                 " must lie between min and max");
      recordOk = false;
    }

    const std::string* scope = field("scope");
    const std::string* layerId = field("layerId");
    const std::string* groupId = field("groupId");
    const std::string* fxId = field("fxId");
    const std::string* property = field("property");
    const std::string* providerParam = field("providerParam");

    const bool hasTargetField = scope != nullptr || layerId != nullptr ||
                                groupId != nullptr || fxId != nullptr ||
                                property != nullptr || providerParam != nullptr;
    if (hasTargetField) {
      parameter.hasTarget = true;
      if (scope == nullptr) {
        report(issues, Severity::Error, kParamsKey,
               parameterLabel(parameter, index) +
                   " has target fields but no \"scope\"");
        recordOk = false;
      } else {
        parameter.target.scope = *scope;
        if (*scope != "bank" && *scope != "event" && *scope != "layer" &&
            *scope != "group" && *scope != "fx") {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) + " scope \"" + *scope +
                     "\" must be bank, event, layer, group or fx");
          recordOk = false;
        }
      }

      if ((property == nullptr) == (providerParam == nullptr)) {
        report(issues, Severity::Error, kParamsKey,
               parameterLabel(parameter, index) +
                   " must have exactly one of \"property\" and "
                   "\"providerParam\"");
        recordOk = false;
      }

      if (property != nullptr) {
        parameter.target.property = *property;
        if (!isValidPropertyName(*property)) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) + " property \"" + *property +
                     "\" is not a valid property name");
          recordOk = false;
        }
        double rangeMin = 0;
        double rangeMax = 0;
        if (scope != nullptr &&
            propertyRange(*scope, *property, rangeMin, rangeMax)) {
          if ((haveMin && parameter.min < rangeMin) ||
              (haveMax && parameter.max > rangeMax)) {
            report(issues, Severity::Error, kParamsKey,
                   parameterLabel(parameter, index) + " range " +
                       numberText(parameter.min) + ".." +
                       numberText(parameter.max) +
                       " exceeds the legal range " + numberText(rangeMin) +
                       ".." + numberText(rangeMax) + " for " + *scope + "." +
                       *property);
            recordOk = false;
          }
        } else if (scope != nullptr && *scope != "fx") {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) + " property \"" + *property +
                     "\" is not valid for scope \"" + *scope + "\"");
          recordOk = false;
        }
      }

      if (providerParam != nullptr) {
        parameter.target.providerParam = *providerParam;
        if (!isValidPropertyName(*providerParam)) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) + " providerParam \"" +
                     *providerParam + "\" is not a valid parameter name");
          recordOk = false;
        }
        if (scope != nullptr && *scope != "layer" && *scope != "fx") {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " providerParam is only valid for layer or fx targets");
          recordOk = false;
        }
        if ((haveMin && parameter.min < 0) || (haveMax && parameter.max > 1)) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " providerParam range must stay within 0..1");
          recordOk = false;
        }
      }

      if (scope != nullptr && *scope == "layer") {
        if (layerId == nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " layer target needs \"layerId\"");
          recordOk = false;
        }
        if (groupId != nullptr || fxId != nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " layer target only accepts \"layerId\"");
          recordOk = false;
        }
      } else if (scope != nullptr && *scope == "group") {
        if (groupId == nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " group target needs \"groupId\"");
          recordOk = false;
        }
        if (layerId != nullptr || fxId != nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " group target only accepts \"groupId\"");
          recordOk = false;
        }
      } else if (scope != nullptr && *scope == "fx") {
        if (fxId == nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " fx target needs \"fxId\"");
          recordOk = false;
        }
        if (groupId == nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " fx target needs \"groupId\" (or \"master\")");
          recordOk = false;
        }
        if (layerId != nullptr) {
          report(issues, Severity::Error, kParamsKey,
                 parameterLabel(parameter, index) +
                     " fx target does not accept \"layerId\"");
          recordOk = false;
        }
      } else if (scope != nullptr &&
                 (layerId != nullptr || groupId != nullptr || fxId != nullptr)) {
        report(issues, Severity::Error, kParamsKey,
               parameterLabel(parameter, index) + " scope \"" + *scope +
                   "\" does not accept an owner id");
        recordOk = false;
      }

      if (layerId != nullptr) parameter.target.layerId = *layerId;
      if (groupId != nullptr) parameter.target.groupId = *groupId;
      if (fxId != nullptr) parameter.target.fxId = *fxId;
    }

    if (!parameter.name.empty() && !names.insert(parameter.name).second) {
      report(issues, Severity::Error, kParamsKey,
             parameterLabel(parameter, index) +
                 " name is used by more than one parameter");
      recordOk = false;
    }
    if (parameter.hasTarget) {
      const std::string targetKey = parameterTargetKey(parameter);
      if (!targetKey.empty() && !targets.insert(targetKey).second) {
        report(issues, Severity::Error, kParamsKey,
               parameterLabel(parameter, index) +
                   " target is driven by more than one parameter");
        recordOk = false;
      }
    }

    parameters.push_back(std::move(parameter));
    if (!recordOk) ok = false;
  }

  return ok;
}

std::string serialiseParameters(const std::vector<ParameterSpec>& parameters) {
  std::string text;
  for (const ParameterSpec& parameter : parameters) {
    if (!text.empty()) text.push_back(';');
    text += "id=" + parameter.id;
    text += ",name=" + parameter.name;
    text += ",min=" + numberText(parameter.min);
    text += ",max=" + numberText(parameter.max);
    text += ",default=" + numberText(parameter.defaultValue);
    if (!parameter.label.empty()) text += ",label=" + parameter.label;
    if (parameter.hasTarget) {
      const ParameterTarget& target = parameter.target;
      if (!target.scope.empty()) text += ",scope=" + target.scope;
      if (!target.layerId.empty()) text += ",layerId=" + target.layerId;
      if (!target.groupId.empty()) text += ",groupId=" + target.groupId;
      if (!target.fxId.empty()) text += ",fxId=" + target.fxId;
      if (!target.property.empty()) text += ",property=" + target.property;
      if (!target.providerParam.empty()) {
        text += ",providerParam=" + target.providerParam;
      }
    }
  }
  return text;
}

void validateParameterProviders(const std::vector<ParameterSpec>& parameters,
                                const ParameterProviderMapping& mapping,
                                const ProviderCatalog& catalog,
                                std::vector<Issue>& issues) {
  for (const ParameterSpec& parameter : parameters) {
    if (!parameter.hasTarget || parameter.target.providerParam.empty()) continue;

    const std::string label =
        "parameter \"" + (parameter.name.empty() ? parameter.id : parameter.name) +
        "\" (id \"" + parameter.id + "\")";
    std::string provider;
    std::string owner;
    if (parameter.target.scope == "fx") {
      owner = parameter.target.fxId;
      const auto entry = mapping.fxProviders.find(owner);
      if (entry != mapping.fxProviders.end()) provider = entry->second;
    } else if (parameter.target.scope == "layer") {
      owner = parameter.target.layerId;
      const auto entry = mapping.layerProviders.find(owner);
      if (entry != mapping.layerProviders.end()) provider = entry->second;
    } else {
      continue;
    }

    if (provider.empty()) {
      report(issues, Severity::Warning, kParamsKey,
             label + ": no provider is registered for " +
                 parameter.target.scope + " \"" + owner + "\"");
      continue;
    }

    const auto providerEntry = catalog.parameters.find(provider);
    if (providerEntry == catalog.parameters.end()) {
      report(issues, Severity::Error, kParamsKey,
             label + ": provider \"" + provider +
                 "\" is not in the provider registry");
      continue;
    }

    const auto& declared = providerEntry->second;
    if (std::find(declared.begin(), declared.end(),
                  parameter.target.providerParam) == declared.end()) {
      report(issues, Severity::Error, kParamsKey,
             label + ": provider \"" + provider +
                 "\" does not declare parameter \"" +
                 parameter.target.providerParam + "\"");
    }
  }
}

void parseBank(const Fields& fields, BankMetadata& bank, std::vector<Issue>& issues) {
  bank = BankMetadata{};

  const std::string* id = find(fields, kBankIdKey);
  if (id == nullptr || id->empty()) {
    report(issues, Severity::Error, kBankIdKey,
           std::string("missing or empty ") + kBankIdKey);
  } else {
    bank.id = *id;
    if (!isValidId(*id)) {
      report(issues, Severity::Error, kBankIdKey,
             std::string(kBankIdKey) + " \"" + *id + "\" is not a valid id");
    }
  }

  const std::string* name = find(fields, kBankNameKey);
  if (name == nullptr || name->empty()) {
    bank.name.clear();
    report(issues, Severity::Warning, kBankNameKey,
           std::string("missing or empty ") + kBankNameKey +
               "; the bank track name is used");
  } else {
    bank.name = *name;
  }

  if (const std::string* params = find(fields, kParamsKey)) {
    parseParameters(*params, bank.parameterSpecs, issues);
  }

  for (const auto& entry : fields) {
    if (entry.first == kParamsKey) continue;
    if (!startsWith(entry.first, kBankParameterPrefix)) continue;

    const std::string parameterName =
        entry.first.substr(std::string(kBankParameterPrefix).size());
    if (parameterName.empty()) {
      report(issues, Severity::Warning, entry.first,
             std::string(kBankParameterPrefix) + " key has no parameter name");
    } else if (!isValidParameterName(parameterName)) {
      report(issues, Severity::Error, entry.first,
             "bank parameter name \"" + parameterName +
                 "\" must match [A-Za-z_][A-Za-z0-9_]{0,63}");
    } else {
      bank.parameters[parameterName] = entry.second;
    }
  }
}

void parseEvent(const Fields& fields, EventMetadata& event,
                std::vector<Issue>& issues) {
  event = EventMetadata{};

  const std::string* id = find(fields, kEventIdKey);
  if (id == nullptr || id->empty()) {
    report(issues, Severity::Error, kEventIdKey,
           std::string("missing or empty ") + kEventIdKey);
  } else {
    event.id = *id;
    if (!isValidId(*id)) {
      report(issues, Severity::Error, kEventIdKey,
             std::string(kEventIdKey) + " \"" + *id + "\" is not a valid id");
    }
  }

  const std::string* type = find(fields, kEventTypeKey);
  if (type == nullptr || type->empty()) {
    event.type.clear();
    report(issues, Severity::Warning, kEventTypeKey,
           std::string("missing or empty ") + kEventTypeKey +
               "; treating the event as action");
  } else {
    event.type = *type;
    if (!isValidEventType(*type)) {
      report(issues, Severity::Error, kEventTypeKey,
             std::string(kEventTypeKey) + " \"" + *type +
                 "\" must be action or timeline");
    }
  }

  if (const std::string* params = find(fields, kParamsKey)) {
    parseParameters(*params, event.parameters, issues);
  }
}

void parseSegment(const Fields& fields, SegmentMetadata& segment,
                  std::vector<Issue>& issues) {
  segment = SegmentMetadata{};

  const std::string* id = find(fields, kSegmentIdKey);
  if (id == nullptr || id->empty()) {
    report(issues, Severity::Error, kSegmentIdKey,
           std::string("missing or empty ") + kSegmentIdKey);
  } else {
    segment.id = *id;
    if (!isValidId(*id)) {
      report(issues, Severity::Error, kSegmentIdKey,
             std::string(kSegmentIdKey) + " \"" + *id + "\" is not a valid id");
    }
  }

  const std::string* loop = find(fields, kSegmentLoopKey);
  if (loop == nullptr) {
    segment.loop = false;
  } else if (*loop == "0") {
    segment.loop = false;
  } else if (*loop == "1") {
    segment.loop = true;
  } else {
    report(issues, Severity::Error, kSegmentLoopKey,
           std::string(kSegmentLoopKey) + " \"" + *loop + "\" must be 0 or 1");
  }
}

Fields serialise(const BankMetadata& bank) {
  Fields fields;
  fields[kBankIdKey] = bank.id;
  fields[kBankNameKey] = bank.name;

  for (const auto& parameter : bank.parameters) {
    fields[std::string(kBankParameterPrefix) + parameter.first] = parameter.second;
  }
  if (!bank.parameterSpecs.empty()) {
    fields[kParamsKey] = serialiseParameters(bank.parameterSpecs);
  }
  return fields;
}

Fields serialise(const EventMetadata& event) {
  Fields fields;
  fields[kEventIdKey] = event.id;
  fields[kEventTypeKey] = event.type;
  if (!event.parameters.empty()) {
    fields[kParamsKey] = serialiseParameters(event.parameters);
  }
  return fields;
}

Fields serialise(const SegmentMetadata& segment) {
  Fields fields;
  fields[kSegmentIdKey] = segment.id;
  fields[kSegmentLoopKey] = segment.loop ? "1" : "0";
  return fields;
}

}  // namespace sprout::metadata

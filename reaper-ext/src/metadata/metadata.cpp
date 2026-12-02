#include "metadata/metadata.h"

#include <cstddef>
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

  for (const auto& entry : fields) {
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
  return fields;
}

Fields serialise(const EventMetadata& event) {
  Fields fields;
  fields[kEventIdKey] = event.id;
  fields[kEventTypeKey] = event.type;
  return fields;
}

Fields serialise(const SegmentMetadata& segment) {
  Fields fields;
  fields[kSegmentIdKey] = segment.id;
  fields[kSegmentLoopKey] = segment.loop ? "1" : "0";
  return fields;
}

}  // namespace sprout::metadata

#include "runtime_parameters.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "layout/layout.h"
#include "metadata/metadata.h"
#include "parameters/targets.h"
#include "providers/provider_catalog.h"
#include "reaper_api.h"
#include "reaper_layout.h"

namespace sprout::runtime_parameters {
namespace {

constexpr const char* kTitle = "Sprout: Runtime parameters";

std::string trackString(MediaTrack* track, const char* key) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return {};
  std::vector<char> buffer(131072, '\0');
  const std::string fullKey = std::string("P_EXT:") + key;
  if (!GetSetMediaTrackInfo_String(track, fullKey.c_str(), buffer.data(), false)) {
    return {};
  }
  return std::string(buffer.data());
}

void setTrackString(MediaTrack* track, const char* key,
                    const std::string& value) {
  if (track == nullptr || GetSetMediaTrackInfo_String == nullptr) return;
  const std::string fullKey = std::string("P_EXT:") + key;
  GetSetMediaTrackInfo_String(track, fullKey.c_str(),
                              const_cast<char*>(value.c_str()), true);
}

int trackIndexOf(MediaTrack* track) {
  const int count = CountTracks(nullptr);
  for (int index = 0; index < count; index += 1) {
    if (GetTrack(nullptr, index) == track) return index;
  }
  return -1;
}

std::string trim(const std::string& value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return value;
}

bool contains(const std::string& haystack, const std::string& needle) {
  return lower(haystack).find(lower(needle)) != std::string::npos;
}

bool parseNumber(const std::string& text, double& value) {
  char* end = nullptr;
  value = std::strtod(text.c_str(), &end);
  return end != text.c_str() && *end == '\0' && std::isfinite(value);
}

std::string formatNumber(double value) {
  std::ostringstream out;
  out << std::setprecision(9) << value;
  return out.str();
}

std::vector<std::string> splitCsv(const std::string& value) {
  std::vector<std::string> fields;
  std::string current;
  for (const char character : value) {
    if (character == ',') {
      fields.push_back(current);
      current.clear();
    } else {
      current.push_back(character);
    }
  }
  fields.push_back(current);
  return fields;
}

std::string sanitiseCaption(std::string value) {
  for (char& character : value) {
    if (character == ',' || character == '\n' || character == '\r') {
      character = ' ';
    }
  }
  return value;
}

struct Context {
  // Held by pointer so the selected bank/event/group pointers survive the
  // Context being moved out of loadContext().
  std::unique_ptr<layout::ProjectLayout> layout;
  const layout::LayoutBank* bank = nullptr;
  const layout::LayoutEvent* event = nullptr;
  const layout::LayoutGroup* group = nullptr;
  providers::Catalog catalog;
};

Context loadContext(MediaTrack* track) {
  Context context;
  context.layout =
      std::make_unique<layout::ProjectLayout>(detectReaperLayout());
  const int index = trackIndexOf(track);

  for (auto& bank : context.layout->banks) {
    if (bank.trackIndex == index) context.bank = &bank;
    for (auto& event : bank.events) {
      if (event.trackIndex == index) {
        context.bank = &bank;
        context.event = &event;
      }
      for (auto& group : event.groups) {
        if (group.trackIndex == index) {
          context.bank = &bank;
          context.event = &event;
          context.group = &group;
        }
      }
    }
  }

  context.catalog = providers::scan(providers::defaultDirectories());
  return context;
}

std::vector<metadata::ParameterSpec> readParameters(MediaTrack* track,
                                                     std::string& error) {
  std::vector<metadata::ParameterSpec> parameters;
  std::vector<metadata::Issue> issues;
  metadata::parseParameters(trackString(track, metadata::kParamsKey), parameters,
                            issues);
  if (!issues.empty()) {
    error = issues.front().message;
    parameters.clear();
  }
  return parameters;
}

bool validateParameters(const std::vector<metadata::ParameterSpec>& parameters,
                        std::string& error) {
  std::vector<metadata::ParameterSpec> parsed;
  std::vector<metadata::Issue> issues;
  metadata::parseParameters(metadata::serialiseParameters(parameters), parsed,
                            issues);
  if (!issues.empty()) {
    error = issues.front().message;
    return false;
  }
  return true;
}

void writeParameters(MediaTrack* track,
                     const std::vector<metadata::ParameterSpec>& parameters) {
  setTrackString(track, metadata::kParamsKey,
                 metadata::serialiseParameters(parameters));
}

std::string providerForFx(const layout::LayoutEvent& event,
                          const std::string& fxId) {
  for (const auto& processor : event.extFx) {
    if (processor.id == fxId) return processor.provider;
  }
  for (const auto& group : event.groups) {
    for (const auto& processor : group.extFx) {
      if (processor.id == fxId) return processor.provider;
    }
  }
  return {};
}

std::string layerName(const layout::LayoutEvent& event,
                      const std::string& layerId) {
  for (const auto& layer : event.layers) {
    if (layer.id == layerId) {
      return layer.name.empty() ? layer.id : layer.name;
    }
  }
  for (const auto& group : event.groups) {
    for (const auto& layer : group.layers) {
      if (layer.id == layerId) {
        return layer.name.empty() ? layer.id : layer.name;
      }
    }
  }
  return layerId;
}

std::string groupName(const layout::LayoutEvent& event,
                      const std::string& groupId) {
  if (groupId == "master") return "master";
  for (const auto& group : event.groups) {
    if (group.id == groupId) return group.name.empty() ? group.id : group.name;
  }
  return groupId;
}

std::string badge(const Context& context, const metadata::ParameterSpec& param) {
  if (!param.hasTarget || param.target.providerParam.empty()) return {};
  if (param.target.scope != "fx" || context.event == nullptr) {
    return " [provider owner not resolvable]";
  }
  const std::string provider =
      providerForFx(*context.event, param.target.fxId);
  if (provider.empty()) return " [provider owner not found]";
  const providers::Provider* entry = context.catalog.find(provider);
  if (entry == nullptr) return " [missing provider \"" + provider + "\"]";
  if (!entry->platformBinary) {
    return " [provider unavailable \"" + provider + "\"]";
  }
  return {};
}

std::string describeTarget(const Context& context,
                           const metadata::ParameterSpec& param) {
  if (!param.hasTarget) return "no target";
  const metadata::ParameterTarget& target = param.target;
  const std::string binding = !target.property.empty()
                                  ? target.property
                                  : "providerParam " + target.providerParam;
  std::string text;
  if (target.scope == "bank") {
    text = "bank / " + binding;
  } else if (target.scope == "event") {
    text = "event / " + binding;
  } else if (target.scope == "group") {
    text = "group \"" +
           (context.event != nullptr
                ? groupName(*context.event, target.groupId)
                : target.groupId) +
           "\" / " + binding;
  } else if (target.scope == "layer") {
    text = "layer \"" +
           (context.event != nullptr
                ? layerName(*context.event, target.layerId)
                : target.layerId) +
           "\" / " + binding;
  } else if (target.scope == "fx") {
    text = "fx \"" + target.fxId + "\" on group \"" +
           (context.event != nullptr
                ? groupName(*context.event, target.groupId)
                : target.groupId) +
           "\" / " + binding;
    if (context.event != nullptr) {
      const std::string provider = providerForFx(*context.event, target.fxId);
      if (!provider.empty()) text += " (provider " + provider + ")";
    }
  } else {
    text = target.scope + " / " + binding;
  }
  return text + badge(context, param);
}

bool chooseFromList(const std::string& title, const std::vector<std::string>& items,
                    std::size_t& selected) {
  if (items.empty() || GetUserInputs == nullptr) return false;

  std::string filter;
  for (;;) {
    std::vector<std::size_t> matches;
    for (std::size_t index = 0; index < items.size(); index += 1) {
      if (filter.empty() || contains(items[index], filter)) {
        matches.push_back(index);
      }
    }
    if (matches.empty()) {
      ShowMessageBox(("Sprout: no match for \"" + filter + "\".").c_str(),
                     title.c_str(), 0);
      filter.clear();
      continue;
    }

    std::ostringstream listing;
    const std::size_t limit = std::min<std::size_t>(matches.size(), 40);
    for (std::size_t index = 0; index < limit; index += 1) {
      if (index > 0) listing << " | ";
      listing << (index + 1) << ") " << sanitiseCaption(items[matches[index]]);
    }
    if (matches.size() > limit) {
      listing << " | ... " << (matches.size() - limit) << " more";
    }

    const std::string values = listing.str() + ",";
    char buffer[8192] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", values.c_str());
    if (!GetUserInputs(title.c_str(), 2,
                       "Targets,Number or filter", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return false;
    }
    const std::vector<std::string> fields = splitCsv(buffer);
    const std::string answer = trim(fields.size() > 1 ? fields[1] : "");

    double number = 0;
    if (parseNumber(answer, number)) {
      const int choice = static_cast<int>(number);
      if (choice >= 1 && static_cast<std::size_t>(choice) <= matches.size()) {
        selected = matches[static_cast<std::size_t>(choice - 1)];
        return true;
      }
      ShowMessageBox("Sprout: that number is out of range.", title.c_str(), 0);
      continue;
    }

    filter = answer;
  }
}

bool chooseInstance(const std::vector<parameters::InstanceOption>& options,
                    std::size_t& selected) {
  std::vector<std::string> labels;
  labels.reserve(options.size());
  for (const auto& option : options) labels.push_back(option.label);
  return chooseFromList(kTitle, labels, selected);
}

bool chooseProperty(const parameters::InstanceOption& instance,
                    parameters::PropertyOption& selected) {
  const std::vector<parameters::PropertyOption> properties =
      parameters::propertiesFor(instance);
  std::vector<std::string> labels;
  for (const auto& property : properties) {
    labels.push_back(property.name + " (" + formatNumber(property.min) + ".." +
                     formatNumber(property.max) + ")");
  }
  std::size_t index = 0;
  if (!chooseFromList(kTitle, labels, index)) return false;
  selected = properties[index];
  return true;
}

bool chooseProviderParameter(const providers::Provider& provider,
                             providers::Parameter& selected) {
  if (provider.parameters.empty()) {
    ShowMessageBox(("Sprout: provider \"" + provider.id +
                    "\" declares no public parameters.")
                       .c_str(),
                   kTitle, 0);
    return false;
  }

  std::vector<std::string> labels;
  for (const auto& parameter : provider.parameters) {
    labels.push_back(parameter.id + " (" + parameter.label +
                     ", default " + formatNumber(parameter.defaultValue) + ")");
  }
  std::size_t index = 0;
  if (!chooseFromList("Sprout: provider \"" + provider.id + "\" parameters",
                      labels, index)) {
    return false;
  }
  selected = provider.parameters[index];
  return true;
}

bool uniqueName(const std::string& name,
                const std::vector<metadata::ParameterSpec>& existing) {
  for (const auto& parameter : existing) {
    if (parameter.name == name) return false;
  }
  return true;
}

bool promptFields(parameters::InstanceOption instance, const std::string& binding,
                  double limitMin, double limitMax, double suggestedMin,
                  double suggestedMax, double suggestedDefault,
                  const std::string& suggestedName,
                  const std::string& suggestedLabel,
                  const std::vector<metadata::ParameterSpec>& existing,
                  metadata::ParameterSpec& parameter) {
  if (GetUserInputs == nullptr) return false;

  std::string name = suggestedName;
  if (name.empty()) {
    int suffix = 0;
    name = parameters::suggestName(instance, binding, suffix);
    while (!uniqueName(name, existing)) {
      suffix += 1;
      name = parameters::suggestName(instance, binding, suffix);
    }
  }

  std::string label = suggestedLabel.empty() ? binding : suggestedLabel;
  double min = suggestedMin;
  double max = suggestedMax;
  double defaultValue = suggestedDefault;

  for (;;) {
    const std::string values = sanitiseCaption(name) + "," +
                               sanitiseCaption(label) + "," + formatNumber(min) +
                               "," + formatNumber(max) + "," +
                               formatNumber(defaultValue);
    char buffer[2048] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", values.c_str());
    if (!GetUserInputs(kTitle, 5, "Name,Label,Min,Max,Default", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return false;
    }

    const std::vector<std::string> fields = splitCsv(buffer);
    if (fields.size() < 5) {
      ShowMessageBox("Sprout: the parameter dialog returned too few fields.",
                     kTitle, 0);
      continue;
    }

    const std::string nextName = trim(fields[0]);
    if (!metadata::isValidParameterName(nextName)) {
      ShowMessageBox("Sprout: the name must match [A-Za-z_][A-Za-z0-9_]{0,63}.",
                     kTitle, 0);
      continue;
    }
    if (!uniqueName(nextName, existing)) {
      ShowMessageBox("Sprout: that parameter name is already used in this scope.",
                     kTitle, 0);
      continue;
    }

    double nextMin = 0;
    double nextMax = 0;
    double nextDefault = 0;
    if (!parseNumber(trim(fields[2]), nextMin) ||
        !parseNumber(trim(fields[3]), nextMax) ||
        !parseNumber(trim(fields[4]), nextDefault)) {
      ShowMessageBox("Sprout: min, max and default must be numbers.", kTitle, 0);
      continue;
    }
    if (nextMin > nextMax) {
      ShowMessageBox("Sprout: min must not be greater than max.", kTitle, 0);
      continue;
    }
    if (nextDefault < nextMin || nextDefault > nextMax) {
      ShowMessageBox("Sprout: the default must lie between min and max.", kTitle,
                     0);
      continue;
    }
    if (nextMin < limitMin || nextMax > limitMax) {
      ShowMessageBox(("Sprout: the range must stay within " +
                      formatNumber(limitMin) + ".." + formatNumber(limitMax) +
                      ".")
                         .c_str(),
                     kTitle, 0);
      continue;
    }

    name = nextName;
    label = trim(fields[1]);
    min = nextMin;
    max = nextMax;
    defaultValue = nextDefault;
    break;
  }

  parameter.id = layout::newUuidV7();
  parameter.name = name;
  parameter.label = label;
  parameter.min = min;
  parameter.max = max;
  parameter.defaultValue = defaultValue;
  return true;
}

bool duplicateTarget(const metadata::ParameterSpec& candidate,
                     const std::vector<metadata::ParameterSpec>& existing) {
  if (!candidate.hasTarget) return false;
  const std::string key = metadata::parameterTargetKey(candidate);
  if (key.empty()) return false;
  for (const auto& parameter : existing) {
    if (metadata::parameterTargetKey(parameter) == key) return true;
  }
  return false;
}

bool addWizard(const Context& context,
               const std::vector<metadata::ParameterSpec>& existing,
               metadata::ParameterSpec& parameter) {
  std::vector<parameters::InstanceOption> options;
  if (context.event != nullptr) {
    options = parameters::eventInstances(*context.event, context.catalog);
  } else if (context.bank != nullptr) {
    options = parameters::bankInstances(*context.bank);
  }
  if (options.empty()) return false;

  std::size_t instanceIndex = 0;
  if (!chooseInstance(options, instanceIndex)) return false;
  const parameters::InstanceOption instance = options[instanceIndex];

  parameter = metadata::ParameterSpec{};
  parameter.hasTarget = true;

  if (instance.kind == parameters::InstanceKind::ProviderFx) {
    if (instance.providerMissing) {
      ShowMessageBox(("Sprout: provider \"" + instance.providerId +
                      "\" is not installed. Install the package and reopen this "
                      "dialog.")
                         .c_str(),
                     kTitle, 0);
      return false;
    }
    if (instance.providerUnavailable) {
      ShowMessageBox(("Sprout: provider \"" + instance.providerId +
                      "\" has no binary for this platform.")
                         .c_str(),
                     kTitle, 0);
      return false;
    }
    const providers::Provider* provider =
        context.catalog.find(instance.providerId);
    if (provider == nullptr) return false;

    providers::Parameter providerParameter;
    if (!chooseProviderParameter(*provider, providerParameter)) return false;

    parameter.target.scope = "fx";
    parameter.target.groupId = instance.groupId;
    parameter.target.fxId = instance.fxId;
    parameter.target.providerParam = providerParameter.id;
    if (!promptFields(instance, providerParameter.id, 0, 1, 0, 1,
                      providerParameter.defaultValue, {}, providerParameter.label,
                      existing, parameter)) {
      return false;
    }
  } else {
    parameters::PropertyOption property;
    if (!chooseProperty(instance, property)) return false;

    parameter.target.scope = instance.scope;
    parameter.target.groupId = instance.groupId;
    parameter.target.layerId = instance.layerId;
    parameter.target.fxId = instance.fxId;
    parameter.target.property = property.name;
    if (!promptFields(instance, property.name, property.min, property.max,
                      property.min, property.max, property.defaultValue, {},
                      property.name, existing, parameter)) {
      return false;
    }
  }

  if (duplicateTarget(parameter, existing)) {
    ShowMessageBox("Sprout: another parameter already drives that target.", kTitle,
                   0);
    return false;
  }
  return true;
}

void rangeForTarget(const Context& context,
                    const metadata::ParameterTarget& target, double& min,
                    double& max) {
  min = 0;
  max = 1;
  if (target.property.empty()) return;

  double propertyMin = 0;
  double propertyMax = 0;
  if (metadata::propertyRange(target.scope, target.property, propertyMin,
                              propertyMax)) {
    min = propertyMin;
    max = propertyMax;
    return;
  }

  if (target.scope != "fx" || context.event == nullptr) return;
  const auto typeFor = [&target](const std::vector<layout::LayoutFx>& fx) {
    for (const auto& processor : fx) {
      if (processor.id == target.fxId) return processor.type;
    }
    return std::string{};
  };
  std::string type = typeFor(context.event->fx);
  if (type.empty()) {
    for (const auto& group : context.event->groups) {
      type = typeFor(group.fx);
      if (!type.empty()) break;
    }
  }
  if (type.empty()) return;

  parameters::InstanceOption instance;
  instance.kind = parameters::InstanceKind::StandardFx;
  instance.fxType = type;
  for (const auto& property : parameters::propertiesFor(instance)) {
    if (property.name == target.property) {
      min = property.min;
      max = property.max;
      return;
    }
  }
}

bool editFields(const Context& context,
                const std::vector<metadata::ParameterSpec>& existing,
                std::size_t index, metadata::ParameterSpec& parameter) {
  const metadata::ParameterSpec& current = existing[index];
  if (!current.hasTarget) {
    ShowMessageBox("Sprout: this parameter has no target.", kTitle, 0);
    return false;
  }

  double limitMin = 0;
  double limitMax = 1;
  rangeForTarget(context, current.target, limitMin, limitMax);

  parameters::InstanceOption instance;
  instance.kind = parameters::InstanceKind::Event;
  if (current.target.scope == "bank") {
    instance.kind = parameters::InstanceKind::Bank;
    instance.scope = "bank";
  } else if (current.target.scope == "event") {
    instance.scope = "event";
  } else if (current.target.scope == "group") {
    instance.kind = parameters::InstanceKind::Group;
    instance.scope = "group";
    instance.groupId = current.target.groupId;
  } else if (current.target.scope == "layer") {
    instance.kind = parameters::InstanceKind::Layer;
    instance.scope = "layer";
    instance.layerId = current.target.layerId;
  } else {
    instance.kind = parameters::InstanceKind::StandardFx;
    instance.scope = "fx";
    instance.groupId = current.target.groupId;
    instance.fxId = current.target.fxId;
    if (context.event != nullptr) {
      instance.providerId = providerForFx(*context.event, current.target.fxId);
      if (!instance.providerId.empty()) {
        instance.kind = parameters::InstanceKind::ProviderFx;
      }
    }
  }

  // Reuse the existing name so the edit does not trip the duplicate guard.
  std::vector<metadata::ParameterSpec> others;
  for (std::size_t i = 0; i < existing.size(); i += 1) {
    if (i != index) others.push_back(existing[i]);
  }

  metadata::ParameterSpec updated = current;
  if (!promptFields(instance,
                    current.target.property.empty()
                        ? current.target.providerParam
                        : current.target.property,
                    limitMin, limitMax, current.min, current.max,
                    current.defaultValue, current.name, current.label, others,
                    updated)) {
    return false;
  }
  updated.id = current.id;
  updated.hasTarget = true;
  updated.target = current.target;
  parameter = updated;
  return true;
}

std::string describeList(const Context& context,
                         const std::vector<metadata::ParameterSpec>& parameters) {
  if (parameters.empty()) return "(none)";
  std::ostringstream out;
  const std::size_t limit = std::min<std::size_t>(parameters.size(), 30);
  for (std::size_t index = 0; index < limit; index += 1) {
    if (index > 0) out << " | ";
    const metadata::ParameterSpec& parameter = parameters[index];
    out << (index + 1) << ". " << parameter.name << " (" +
               formatNumber(parameter.min) + ".." + formatNumber(parameter.max) +
               ", default " + formatNumber(parameter.defaultValue) + ") -> " +
               describeTarget(context, parameter);
  }
  if (parameters.size() > limit) {
    out << " | ... " << (parameters.size() - limit)
        << " more; use the number to edit or remove";
  }
  return out.str();
}

}  // namespace

Result edit(MediaTrack* track) {
  if (track == nullptr) {
    return {false, "Sprout: select a bank, event or group folder."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  Context context = loadContext(track);
  if (context.bank == nullptr) {
    return {false, "Sprout: select a bank, event or group folder."};
  }

  std::string error;
  std::vector<metadata::ParameterSpec> parameters = readParameters(track, error);
  if (!error.empty()) {
    return {false, "Sprout: existing runtime parameters are invalid. " + error};
  }

  const std::string original = metadata::serialiseParameters(parameters);
  for (;;) {
    const std::string description =
        parameters.empty()
            ? std::string("(none; type add below to create one)")
            : sanitiseCaption(describeList(context, parameters));
    char buffer[8192] = {};
    std::snprintf(buffer, sizeof(buffer), "%s,%s", description.c_str(),
                  parameters.empty() ? "add" : "done");
    if (!GetUserInputs(kTitle, 2,
                       "Current parameters,Command: add / edit <n> / remove <n> "
                       "/ done",
                       buffer, static_cast<int>(sizeof(buffer)))) {
      return {true, "Sprout: runtime parameters unchanged."};
    }

    const std::vector<std::string> fields = splitCsv(buffer);
    const std::string text = trim(fields.size() > 1 ? fields[1] : "");
    if (text.empty() || text == "done") break;

    std::istringstream words(text);
    std::string verb;
    std::string argument;
    words >> verb >> argument;
    verb = lower(verb);

    if (verb == "add") {
      metadata::ParameterSpec added;
      if (!addWizard(context, parameters, added)) continue;
      std::string validation;
      std::vector<metadata::ParameterSpec> candidate = parameters;
      candidate.push_back(added);
      if (!validateParameters(candidate, validation)) {
        ShowMessageBox(("Sprout: " + validation).c_str(), kTitle, 0);
        continue;
      }
      parameters.push_back(std::move(added));
      continue;
    }

    if (verb == "remove") {
      double number = 0;
      if (!parseNumber(argument, number)) {
        ShowMessageBox("Sprout: remove needs a parameter number.", kTitle, 0);
        continue;
      }
      const int position = static_cast<int>(number);
      if (position < 1 || static_cast<std::size_t>(position) > parameters.size()) {
        ShowMessageBox("Sprout: parameter number is out of range.", kTitle, 0);
        continue;
      }
      if (ShowMessageBox("Remove this runtime parameter?", kTitle, 4) == 6) {
        parameters.erase(parameters.begin() + (position - 1));
      }
      continue;
    }

    if (verb == "edit") {
      double number = 0;
      if (!parseNumber(argument, number)) {
        ShowMessageBox("Sprout: edit needs a parameter number.", kTitle, 0);
        continue;
      }
      const int position = static_cast<int>(number);
      if (position < 1 || static_cast<std::size_t>(position) > parameters.size()) {
        ShowMessageBox("Sprout: parameter number is out of range.", kTitle, 0);
        continue;
      }
      metadata::ParameterSpec updated;
      if (!editFields(context, parameters,
                      static_cast<std::size_t>(position - 1), updated)) {
        continue;
      }
      std::vector<metadata::ParameterSpec> candidate = parameters;
      candidate[static_cast<std::size_t>(position - 1)] = updated;
      std::string validation;
      if (!validateParameters(candidate, validation)) {
        ShowMessageBox(("Sprout: " + validation).c_str(), kTitle, 0);
        continue;
      }
      parameters = std::move(candidate);
      continue;
    }

    ShowMessageBox("Sprout: use add, edit <n>, remove <n> or done.", kTitle, 0);
  }

  const std::string serialised = metadata::serialiseParameters(parameters);
  if (serialised == original) {
    return {true, "Sprout: runtime parameters unchanged."};
  }
  writeParameters(track, parameters);
  return {true, "Sprout: runtime parameters updated."};
}

Result exposeFx(MediaTrack* track, const std::string& fxId,
                const std::string& groupId, const std::string& providerId) {
  if (track == nullptr) {
    return {false, "Sprout: select an event or group folder."};
  }
  if (GetUserInputs == nullptr) {
    return {false, "Sprout: this REAPER build has no input dialog."};
  }

  const providers::Catalog catalog =
      providers::scan(providers::defaultDirectories());
  const providers::Provider* provider = catalog.find(providerId);
  if (provider == nullptr) {
    return {false, "Sprout: provider \"" + providerId +
                       "\" is not installed. Install the package first."};
  }
  if (!provider->platformBinary) {
    return {false, "Sprout: provider \"" + providerId +
                       "\" has no binary for this platform."};
  }

  providers::Parameter providerParameter;
  if (!chooseProviderParameter(*provider, providerParameter)) {
    return {true, "Sprout: runtime parameters unchanged."};
  }

  std::string error;
  std::vector<metadata::ParameterSpec> parameters = readParameters(track, error);
  if (!error.empty()) {
    return {false, "Sprout: existing runtime parameters are invalid. " + error};
  }

  parameters::InstanceOption instance;
  instance.kind = parameters::InstanceKind::ProviderFx;
  instance.scope = "fx";
  instance.groupId = groupId;
  instance.fxId = fxId;
  instance.providerId = providerId;

  metadata::ParameterSpec added;
  added.hasTarget = true;
  added.target.scope = "fx";
  added.target.groupId = groupId;
  added.target.fxId = fxId;
  added.target.providerParam = providerParameter.id;
  if (!promptFields(instance, providerParameter.id, 0, 1, 0, 1,
                    providerParameter.defaultValue, {}, providerParameter.label,
                    parameters, added)) {
    return {true, "Sprout: runtime parameters unchanged."};
  }
  if (duplicateTarget(added, parameters)) {
    return {false, "Sprout: another parameter already drives that target."};
  }

  parameters.push_back(added);
  std::string validation;
  if (!validateParameters(parameters, validation)) {
    return {false, "Sprout: " + validation};
  }
  writeParameters(track, parameters);
  return {true, "Sprout: exposed \"" + providerParameter.id + "\" as \"" +
                    added.name + "\"."};
}

}  // namespace sprout::runtime_parameters

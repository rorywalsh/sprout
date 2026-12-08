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

#include "export_reaper.h"
#include "layout/layout.h"
#include "menu_picker.h"
#include "metadata/metadata.h"
#include "parameters/targets.h"
#include "properties_ui.h"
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

struct Context {
  // Held by pointer so the selected bank/event/group pointers survive the
  // Context being moved out of loadContext().
  std::unique_ptr<layout::ProjectLayout> layout;
  const layout::LayoutBank* bank = nullptr;
  const layout::LayoutEvent* event = nullptr;
  const layout::LayoutGroup* group = nullptr;
  MediaTrack* selectionTrack = nullptr;
  providers::Catalog catalog;
};

Context loadContext(MediaTrack* track) {
  Context context;
  context.selectionTrack = track;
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

MediaTrack* fxOwnerTrack(const Context& context) {
  int trackIndex = -1;
  if (context.group != nullptr) {
    trackIndex = context.group->trackIndex;
  } else if (context.event != nullptr) {
    trackIndex = context.event->trackIndex;
  }
  if (trackIndex < 0 || CountTracks == nullptr || GetTrack == nullptr) {
    return nullptr;
  }
  return GetTrack(nullptr, trackIndex);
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

std::string targetLabel(const exporter::ValidationTarget& target) {
  if (!target.configured) return "Runtime profile: none";
  if (!target.loaded) return "Runtime profile: " + target.path + " [unreadable]";
  return "Runtime profile: " +
         (target.capabilities.name.empty() ? target.path
                                           : target.capabilities.name);
}

std::string badge(const Context& context,
                  const exporter::ValidationTarget& target,
                  const metadata::ParameterSpec& param) {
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
  if (!exporter::providerSupported(target, *entry)) {
    return " [not in target]";
  }
  return {};
}

bool chooseFromList(const std::string& title, const std::vector<std::string>& items,
                    std::size_t& selected) {
  if (items.empty()) return false;
  const int index = menu_picker::choose(title, items);
  if (index < 0) return false;
  selected = static_cast<std::size_t>(index);
  return true;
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

  // Single-field prompts keep the dialog independent of any CSV separator.
  for (;;) {
    char buffer[256] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", name.c_str());
    if (!GetUserInputs(kTitle, 1, "Name", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return false;
    }
    const std::string nextName = trim(buffer);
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
    name = nextName;
    break;
  }

  for (;;) {
    char buffer[512] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", label.c_str());
    if (!GetUserInputs(kTitle, 1, "Label", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return false;
    }
    const std::string nextLabel = trim(buffer);
    if (nextLabel.find_first_of(",;=\n\r") != std::string::npos) {
      ShowMessageBox("Sprout: the label cannot contain , ; = or newlines.",
                     kTitle, 0);
      continue;
    }
    label = nextLabel;
    break;
  }

  for (;;) {
    char buffer[256] = {};
    std::snprintf(buffer, sizeof(buffer), "%s %s %s", formatNumber(min).c_str(),
                  formatNumber(max).c_str(),
                  formatNumber(defaultValue).c_str());
    if (!GetUserInputs(kTitle, 1, "Min Max Default (space separated)", buffer,
                       static_cast<int>(sizeof(buffer)))) {
      return false;
    }

    std::istringstream tokens(buffer);
    std::string minText;
    std::string maxText;
    std::string defaultText;
    std::string extra;
    double nextMin = 0;
    double nextMax = 0;
    double nextDefault = 0;
    if (!(tokens >> minText >> maxText >> defaultText) || (tokens >> extra) ||
        !parseNumber(minText, nextMin) || !parseNumber(maxText, nextMax) ||
        !parseNumber(defaultText, nextDefault)) {
      ShowMessageBox("Sprout: enter min, max and default as three numbers.",
                     kTitle, 0);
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

bool addWizard(Context& context,
               const exporter::ValidationTarget& target,
               const std::vector<metadata::ParameterSpec>& existing,
               metadata::ParameterSpec& parameter, int depth = 0) {
  if (depth > 4) return false;
  std::vector<parameters::InstanceOption> options;
  if (context.event != nullptr) {
    options = parameters::eventInstances(*context.event, context.catalog);
  } else if (context.bank != nullptr) {
    options = parameters::bankInstances(*context.bank);
  }

  options.erase(
      std::remove_if(options.begin(), options.end(),
                     [&](const parameters::InstanceOption& option) {
                       if (option.kind == parameters::InstanceKind::StandardFx) {
                         return !exporter::standardFxSupported(target,
                                                               option.fxType);
                       }
                       if (option.kind == parameters::InstanceKind::ProviderFx) {
                         const providers::Provider* provider =
                             context.catalog.find(option.providerId);
                         return provider != nullptr &&
                                !exporter::providerSupported(target, *provider);
                       }
                       return false;
                     }),
      options.end());

  if (context.event != nullptr && fxOwnerTrack(context) != nullptr) {
    parameters::InstanceOption addStandard;
    addStandard.kind = parameters::InstanceKind::AddStandardFx;
    addStandard.label = "＋ Add standard FX...";
    options.insert(options.begin(), std::move(addStandard));

    parameters::InstanceOption addProvider;
    addProvider.kind = parameters::InstanceKind::AddProviderFx;
    addProvider.label = "＋ Add provider FX...";
    options.insert(options.begin() + 1, std::move(addProvider));
  }

  if (options.empty()) {
    ShowMessageBox("Sprout: no targets in this bank are supported by the "
                   "runtime profile.",
                   kTitle, 0);
    return false;
  }

  std::size_t instanceIndex = 0;
  if (!chooseInstance(options, instanceIndex)) return false;
  const parameters::InstanceOption instance = options[instanceIndex];

  if (instance.kind == parameters::InstanceKind::AddStandardFx ||
      instance.kind == parameters::InstanceKind::AddProviderFx) {
    MediaTrack* owner = fxOwnerTrack(context);
    if (owner == nullptr) {
      ShowMessageBox("Sprout: cannot find the event or group folder.", kTitle, 0);
      return false;
    }
    const properties_ui::Result result =
        instance.kind == parameters::InstanceKind::AddStandardFx
            ? properties_ui::editBankFx(owner)
            : properties_ui::editExtensionFx(owner);
    if (!result.ok) {
      if (!result.message.empty()) {
        ShowMessageBox(result.message.c_str(), kTitle, 0);
      }
      return false;
    }
    MediaTrack* selection = context.selectionTrack;
    context = loadContext(selection);
    return addWizard(context, target, existing, parameter, depth + 1);
  }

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

  const exporter::ValidationTarget validationTarget =
      exporter::currentValidationTarget();

  // Opening the manager on an empty scope goes straight to the Add wizard.
  if (parameters.empty()) {
    metadata::ParameterSpec added;
    if (!addWizard(context, validationTarget, parameters, added)) {
      return {true, "Sprout: runtime parameters unchanged."};
    }
    parameters.push_back(std::move(added));
  }

  const std::string original = metadata::serialiseParameters(parameters);

  enum Action { kAdd = 1, kEdit, kRemove, kDone };

  const auto shortTarget = [&](const metadata::ParameterSpec& parameter) {
    if (!parameter.hasTarget) return std::string("no target");
    const metadata::ParameterTarget& target = parameter.target;
    const std::string binding = !target.property.empty()
                                    ? target.property
                                    : "providerParam " + target.providerParam;
    std::string scope = target.scope;
    if (target.scope == "fx") {
      scope = "fx " + target.fxId.substr(0, 8);
    } else if (target.scope == "layer" && context.event != nullptr) {
      scope = "layer \"" + layerName(*context.event, target.layerId) + "\"";
    } else if (target.scope == "group" && context.event != nullptr) {
      scope = "group \"" + groupName(*context.event, target.groupId) + "\"";
    }
    return scope + " / " + binding +
           badge(context, validationTarget, parameter);
  };

  const auto chooseParameter = [&](const std::string& action,
                                   std::size_t& index) -> bool {
    std::vector<std::string> labels;
    for (const auto& parameter : parameters) {
      labels.push_back(parameter.name + " -> " + shortTarget(parameter));
    }
    return chooseFromList(kTitle + std::string(" - ") + action, labels, index);
  };

  for (;;) {
    std::vector<menu_picker::Entry> entries;
    if (validationTarget.configured) {
      menu_picker::Entry targetHeader;
      targetHeader.enabled = false;
      targetHeader.label = targetLabel(validationTarget);
      entries.push_back(targetHeader);
    }
    for (std::size_t i = 0; i < parameters.size(); i += 1) {
      menu_picker::Entry header;
      header.enabled = false;
      header.label = std::to_string(i + 1) + ") " + parameters[i].name + " -> " +
                     shortTarget(parameters[i]);
      entries.push_back(header);
    }
    if (!entries.empty()) {
      menu_picker::Entry separator;
      separator.separator = true;
      entries.push_back(separator);
    }
    entries.push_back({"Add parameter...", kAdd});
    if (!parameters.empty()) {
      entries.push_back({"Edit parameter...", kEdit});
      entries.push_back({"Remove parameter...", kRemove});
    }
    entries.push_back({"Done", kDone});

    const int action = menu_picker::choose(kTitle, entries);
    if (action < 0 || action == kDone) break;

    if (action == kAdd) {
      metadata::ParameterSpec added;
      if (!addWizard(context, validationTarget, parameters, added)) continue;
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

    if (parameters.empty()) continue;
    std::size_t index = 0;
    if (!chooseParameter(action == kEdit ? "edit" : "remove", index)) continue;

    if (action == kEdit) {
      metadata::ParameterSpec updated;
      if (!editFields(context, parameters, index, updated)) continue;
      std::vector<metadata::ParameterSpec> candidate = parameters;
      candidate[index] = updated;
      std::string validation;
      if (!validateParameters(candidate, validation)) {
        ShowMessageBox(("Sprout: " + validation).c_str(), kTitle, 0);
        continue;
      }
      parameters = std::move(candidate);
    } else if (action == kRemove) {
      if (ShowMessageBox("Remove this runtime parameter?", kTitle, 4) == 6) {
        parameters.erase(parameters.begin() +
                         static_cast<std::ptrdiff_t>(index));
      }
    }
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
  const exporter::ValidationTarget target = exporter::currentValidationTarget();
  if (!exporter::providerSupported(target, *provider)) {
    return {false, "Sprout: provider \"" + providerId +
                       "\" is not in the runtime profile."};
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

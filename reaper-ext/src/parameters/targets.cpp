#include "parameters/targets.h"

#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace sprout::parameters {
namespace {

std::string sanitiseName(const std::string& text) {
  std::string name;
  for (const char character : text) {
    if ((character >= 'a' && character <= 'z') ||
        (character >= 'A' && character <= 'Z') ||
        (character >= '0' && character <= '9') || character == '_') {
      name.push_back(character);
    } else if (character == '.' || character == '-' || character == ' ') {
      name.push_back('_');
    }
  }
  if (name.empty()) return "parameter";
  if (!(name.front() >= 'a' && name.front() <= 'z') &&
      !(name.front() >= 'A' && name.front() <= 'Z') && name.front() != '_') {
    name.insert(name.begin(), '_');
  }
  return name;
}

void addStandardFx(std::vector<InstanceOption>& options,
                   const std::vector<layout::LayoutFx>& fx,
                   const std::string& groupId, const std::string& owner) {
  for (const auto& processor : fx) {
    InstanceOption option;
    option.kind = InstanceKind::StandardFx;
    option.scope = "fx";
    option.groupId = groupId;
    option.fxId = processor.id;
    option.fxType = processor.type;
    option.label = "FX " + processor.type + " (" + processor.id.substr(0, 8) +
                   ") on " + owner;
    options.push_back(std::move(option));
  }
}

void addProviderFx(std::vector<InstanceOption>& options,
                   const std::vector<layout::LayoutExtFx>& fx,
                   const std::string& groupId, const std::string& owner,
                   const providers::Catalog& catalog) {
  for (const auto& processor : fx) {
    InstanceOption option;
    option.kind = InstanceKind::ProviderFx;
    option.scope = "fx";
    option.groupId = groupId;
    option.fxId = processor.id;
    option.providerId = processor.provider;
    option.label = "Provider FX \"" + processor.id + "\" (" + processor.provider +
                   ") on " + owner;
    const providers::Provider* provider = catalog.find(processor.provider);
    option.providerMissing = provider == nullptr;
    option.providerUnavailable = provider != nullptr && !provider->platformBinary;
    options.push_back(std::move(option));
  }
}

void addLayers(std::vector<InstanceOption>& options,
               const std::vector<layout::LayoutLayer>& layers,
               const std::string& owner) {
  for (const auto& layer : layers) {
    InstanceOption option;
    option.kind = InstanceKind::Layer;
    option.scope = "layer";
    option.layerId = layer.id;
    option.label = "Layer \"" + (layer.name.empty() ? layer.id : layer.name) +
                   "\" on " + owner;
    options.push_back(std::move(option));
  }
}

}  // namespace

std::vector<InstanceOption> bankInstances(const layout::LayoutBank& bank) {
  InstanceOption option;
  option.kind = InstanceKind::Bank;
  option.scope = "bank";
  option.label = "Bank \"" + bank.name + "\"";
  return {std::move(option)};
}

std::vector<InstanceOption> eventInstances(const layout::LayoutEvent& event,
                                           const providers::Catalog& catalog) {
  std::vector<InstanceOption> options;

  InstanceOption eventOption;
  eventOption.kind = InstanceKind::Event;
  eventOption.scope = "event";
  eventOption.label = "Event \"" + event.name + "\"";
  options.push_back(std::move(eventOption));

  addStandardFx(options, event.fx, "master", "event");
  addProviderFx(options, event.extFx, "master", "event", catalog);
  addLayers(options, event.layers, "event");

  for (const auto& group : event.groups) {
    const std::string owner = "group \"" + group.name + "\"";
    InstanceOption groupOption;
    groupOption.kind = InstanceKind::Group;
    groupOption.scope = "group";
    groupOption.groupId = group.id;
    groupOption.label = "Group \"" + group.name + "\"";
    options.push_back(std::move(groupOption));

    addStandardFx(options, group.fx, group.id, owner);
    addProviderFx(options, group.extFx, group.id, owner, catalog);
    addLayers(options, group.layers, owner);
  }

  return options;
}

std::vector<PropertyOption> propertiesFor(const InstanceOption& instance) {
  switch (instance.kind) {
    case InstanceKind::Bank:
      return {{"reverbSend", 0, 1, 0}};
    case InstanceKind::Event:
      return {{"gainDb", -96, 24, 0},
              {"pan", -1, 1, 0},
              {"pitchSemitones", -48, 48, 0}};
    case InstanceKind::Group:
      return {{"gainDb", -96, 24, 0}, {"pan", -1, 1, 0}};
    case InstanceKind::Layer:
      return {{"gainDb", -96, 24, 0},
              {"pan", -1, 1, 0},
              {"pitchSemitones", -48, 48, 0},
              {"spawnRate", 0, 50, 4}};
    case InstanceKind::StandardFx:
      if (instance.fxType == "gain") return {{"gainDb", -24, 24, 0}};
      if (instance.fxType == "lowpass" || instance.fxType == "highpass" ||
          instance.fxType == "bandpass") {
        return {{"cutoffHz", 20, 24000, 1000}, {"q", 0.05, 20, 0.707}};
      }
      if (instance.fxType == "peaking" || instance.fxType == "lowshelf" ||
          instance.fxType == "highshelf") {
        return {{"cutoffHz", 20, 24000, 1000},
                {"q", 0.05, 20, 0.707},
                {"gainDb", -24, 24, 0}};
      }
      if (instance.fxType == "compressor") {
        return {{"thresholdDb", -96, 0, -20},
                {"ratio", 1, 20, 4},
                {"attackMs", 0, 1000, 10},
                {"releaseMs", 0, 5000, 100},
                {"kneeDb", 0, 40, 6}};
      }
      if (instance.fxType == "delay") {
        return {{"timeMs", 0, 5000, 250},
                {"feedback", 0, 0.99, 0.3},
                {"mix", 0, 1, 0.5}};
      }
      return {};
    case InstanceKind::ProviderFx:
      return {};
    case InstanceKind::AddStandardFx:
    case InstanceKind::AddProviderFx:
      return {};
  }
  return {};
}

std::vector<providers::Parameter> providerParameters(
    const InstanceOption& instance, const providers::Catalog& catalog) {
  if (instance.kind != InstanceKind::ProviderFx) return {};
  const providers::Provider* provider = catalog.find(instance.providerId);
  return provider == nullptr ? std::vector<providers::Parameter>{}
                             : provider->parameters;
}

std::string suggestName(const InstanceOption& instance,
                        const std::string& binding, int suffix) {
  std::string base;
  switch (instance.kind) {
    case InstanceKind::Bank:
      base = "bank_" + binding;
      break;
    case InstanceKind::Event:
      base = "event_" + binding;
      break;
    case InstanceKind::Group:
      base = "group_" + binding;
      break;
    case InstanceKind::Layer:
      base = "layer_" + binding;
      break;
    case InstanceKind::StandardFx:
      base = instance.fxId + "_" + binding;
      break;
    case InstanceKind::ProviderFx:
      base = instance.providerId + "_" + binding;
      break;
    case InstanceKind::AddStandardFx:
    case InstanceKind::AddProviderFx:
      base = binding;
      break;
  }
  std::string name = sanitiseName(base);
  if (suffix > 0) name += "_" + std::to_string(suffix + 1);
  if (name.size() > 64) name.resize(64);
  return name;
}

}  // namespace sprout::parameters

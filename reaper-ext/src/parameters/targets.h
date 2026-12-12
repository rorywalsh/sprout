#pragma once

#include <string>
#include <vector>

#include "layout/layout.h"
#include "providers/provider_catalog.h"

namespace sprout::parameters {

/** One selectable parameter target instance in the Add wizard (T106). */
enum class InstanceKind {
  Bank,
  Event,
  Group,
  Layer,
  StandardFx,
  ProviderFx,
  AddStandardFx,
  AddProviderFx,
};

struct InstanceOption {
  InstanceKind kind = InstanceKind::Event;
  std::string label;
  std::string scope;  // bank | event | group | layer | fx
  std::string groupId;
  std::string layerId;
  std::string fxId;
  std::string providerId;
  std::string fxType;
  bool providerMissing = false;
  bool providerUnavailable = false;
  /** False when the selected runtime profile does not declare this target. */
  bool supported = true;
};

/** One core or standard-FX property that a parameter can drive. */
struct PropertyOption {
  std::string name;
  double min = 0;
  double max = 1;
  double defaultValue = 0;
};

/** Targets available when the manager runs on a bank folder. */
std::vector<InstanceOption> bankInstances(const layout::LayoutBank& bank);

/**
 * Targets available in an event, including its groups, layers, standard FX and
 * extension FX. Provider badges are resolved from the catalog, not the project.
 */
std::vector<InstanceOption> eventInstances(const layout::LayoutEvent& event,
                                           const providers::Catalog& catalog);

/** Core properties for an instance; empty for provider FX (use providerParameters). */
std::vector<PropertyOption> propertiesFor(const InstanceOption& instance);

/** Declared parameters for a provider FX instance; empty when unavailable. */
std::vector<providers::Parameter> providerParameters(
    const InstanceOption& instance, const providers::Catalog& catalog);

/** Suggested ParameterName for a new record; suffix disambiguates duplicates. */
std::string suggestName(const InstanceOption& instance,
                        const std::string& binding, int suffix = 0);

}  // namespace sprout::parameters

#pragma once

#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "layout/layout.h"
#include "metadata/metadata.h"

namespace sprout::exporting {

/** JSON string escaping shared by the exported bank and the preview bank. */
inline std::string jsonString(const std::string& value) {
  std::ostringstream out;
  out << '"';
  for (const unsigned char character : value) {
    switch (character) {
      case '"':
        out << "\\\"";
        break;
      case '\\':
        out << "\\\\";
        break;
      case '\b':
        out << "\\b";
        break;
      case '\f':
        out << "\\f";
        break;
      case '\n':
        out << "\\n";
        break;
      case '\r':
        out << "\\r";
        break;
      case '\t':
        out << "\\t";
        break;
      default:
        if (character < 0x20) {
          out << "\\u" << std::hex << std::setw(4) << std::setfill('0')
              << static_cast<int>(character) << std::dec;
        } else {
          out << static_cast<char>(character);
        }
    }
  }
  out << '"';
  return out.str();
}

inline std::string number(double value) {
  std::ostringstream out;
  out << std::setprecision(9) << value;
  return out.str();
}

inline void writeParameter(std::ostringstream& out,
                           const metadata::ParameterSpec& parameter,
                           const std::string& indent, bool last) {
  const std::string field = indent + "  ";
  out << indent << "{\n";
  out << field << "\"id\": " << jsonString(parameter.id) << ",\n";
  out << field << "\"name\": " << jsonString(parameter.name);
  if (!parameter.label.empty()) {
    out << ",\n" << field << "\"label\": " << jsonString(parameter.label);
  }
  out << ",\n" << field << "\"defaultValue\": " << number(parameter.defaultValue);
  out << ",\n" << field << "\"min\": " << number(parameter.min);
  out << ",\n" << field << "\"max\": " << number(parameter.max);
  if (parameter.hasTarget) {
    out << ",\n" << field << "\"target\": {\n";
    out << field << "  \"scope\": " << jsonString(parameter.target.scope);
    if (!parameter.target.layerId.empty()) {
      out << ",\n" << field << "  \"layerId\": "
          << jsonString(parameter.target.layerId);
    }
    if (!parameter.target.groupId.empty()) {
      out << ",\n" << field << "  \"groupId\": "
          << jsonString(parameter.target.groupId);
    }
    if (!parameter.target.fxId.empty()) {
      out << ",\n" << field << "  \"fxId\": "
          << jsonString(parameter.target.fxId);
    }
    if (!parameter.target.property.empty()) {
      out << ",\n" << field << "  \"property\": "
          << jsonString(parameter.target.property);
    }
    if (!parameter.target.providerParam.empty()) {
      out << ",\n" << field << "  \"providerParam\": "
          << jsonString(parameter.target.providerParam);
    }
    out << "\n" << field << "}";
  }
  out << "\n" << indent << "}";
  if (!last) out << ',';
  out << "\n";
}

inline void writeParameterArray(
    std::ostringstream& out, const std::vector<metadata::ParameterSpec>& parameters,
    const char* indent) {
  out << "[\n";
  const std::string itemIndent = std::string(indent) + "  ";
  for (std::size_t index = 0; index < parameters.size(); index += 1) {
    writeParameter(out, parameters[index], itemIndent,
                   index + 1 == parameters.size());
  }
  out << indent << "]";
}

/** Bank parameters, including the legacy `reverbSend` map entry. */
inline std::vector<metadata::ParameterSpec> bankParameterSpecs(
    const layout::LayoutBank& bank) {
  std::vector<metadata::ParameterSpec> parameters = bank.parameterSpecs;
  std::set<std::string> names;
  for (const auto& parameter : parameters) names.insert(parameter.name);
  for (const auto& legacy : bank.parameters) {
    if (!names.insert(legacy.first).second) continue;
    metadata::ParameterSpec parameter;
    parameter.id = "par_" + legacy.first;
    parameter.name = legacy.first;
    parameter.defaultValue = legacy.second;
    parameter.min = 0;
    parameter.max = 1;
    parameter.hasTarget = true;
    parameter.target.scope = "bank";
    parameter.target.property = "reverbSend";
    parameters.push_back(std::move(parameter));
  }
  return parameters;
}

/** Event parameters plus group-scoped parameters, as exported on the event. */
inline std::vector<metadata::ParameterSpec> mergedEventParameters(
    const layout::LayoutEvent& event) {
  std::vector<metadata::ParameterSpec> parameters = event.parameters;
  for (const auto& group : event.groups) {
    parameters.insert(parameters.end(), group.parameters.begin(),
                      group.parameters.end());
  }
  return parameters;
}

/** Merge and validate event/group parameters for export. */
inline bool collectEventParameters(const layout::LayoutEvent& event,
                                   std::vector<metadata::ParameterSpec>& parameters,
                                   std::string& error) {
  parameters = mergedEventParameters(event);

  std::set<std::string> names;
  std::set<std::string> targets;
  for (const auto& parameter : parameters) {
    if (!names.insert(parameter.name).second) {
      error = "event \"" + event.name + "\" has duplicate parameter name \"" +
              parameter.name + "\"";
      return false;
    }
    if (parameter.hasTarget) {
      const std::string key = metadata::parameterTargetKey(parameter);
      if (!key.empty() && !targets.insert(key).second) {
        error = "event \"" + event.name + "\" drives the same target twice (" +
                key + ")";
        return false;
      }
    }
  }
  return true;
}

/** Write an `FxProcessor` array body (no surrounding brackets) at `indent`. */
inline void writeFxArray(std::ostringstream& out,
                         const std::vector<layout::LayoutFx>& fx,
                         const char* indent) {
  const std::string base(indent);
  const std::string field = base + "  ";
  for (std::size_t index = 0; index < fx.size(); index += 1) {
    const layout::LayoutFx& processor = fx[index];
    out << base << "{\n";
    out << field << "\"id\": " << jsonString(processor.id) << ",\n";
    out << field << "\"type\": " << jsonString(processor.type);
    if (processor.bypass) {
      out << ",\n" << field << "\"bypass\": true";
    }
    out << ",\n" << field << "\"params\": {";
    bool firstParam = true;
    for (const auto& param : processor.params) {
      if (!firstParam) out << ", ";
      firstParam = false;
      out << jsonString(param.first) << ": " << number(param.second);
    }
    out << "}\n";
    out << base << "}";
    if (index + 1 < fx.size()) out << ',';
    out << "\n";
  }
}

/**
 * Write the `extensions` object for custom extension FX, grouped by vendor:
 * `{ "<vendor>": { "fx": [ { "id", "provider", "bypass"?, "params" } ] } }`.
 * Only the provider id and declared public values are written (EXP-33).
 */
inline void writeExtensions(std::ostringstream& out,
                            const std::vector<metadata::ExtFxSpec>& fx,
                            const char* indent) {
  const std::string base(indent);
  std::map<std::string, std::vector<const metadata::ExtFxSpec*>> byVendor;
  for (const metadata::ExtFxSpec& processor : fx) {
    byVendor[processor.vendor].push_back(&processor);
  }

  out << "{\n";
  std::size_t vendorIndex = 0;
  for (const auto& entry : byVendor) {
    out << base << "  " << jsonString(entry.first) << ": {\n";
    out << base << "    \"fx\": [\n";
    const auto& list = entry.second;
    for (std::size_t index = 0; index < list.size(); index += 1) {
      const metadata::ExtFxSpec& processor = *list[index];
      out << base << "      {\n";
      out << base << "        \"id\": " << jsonString(processor.id) << ",\n";
      out << base << "        \"provider\": " << jsonString(processor.provider);
      if (processor.bypass) {
        out << ",\n" << base << "        \"bypass\": true";
      }
      out << ",\n" << base << "        \"params\": {";
      bool firstParam = true;
      for (const auto& param : processor.params) {
        if (!firstParam) out << ", ";
        firstParam = false;
        out << jsonString(param.first) << ": " << number(param.second);
      }
      out << "}\n";
      out << base << "      }";
      if (index + 1 < list.size()) out << ',';
      out << "\n";
    }
    out << base << "    ]\n";
    out << base << "  }";
    if (vendorIndex + 1 < byVendor.size()) out << ',';
    out << "\n";
    vendorIndex += 1;
  }
  out << base << "}";
}

}  // namespace sprout::exporting

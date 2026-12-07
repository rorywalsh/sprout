#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "layout/layout.h"

namespace sprout::exporting {

/** Map key used by the stager: `<event>__<layer>__<variation>`. */
std::string variationKey(const std::string& eventSlug, const std::string& layerSlug,
                         const std::string& variationSlug);

/** Resolved provider version/hash for `requirements.json`. */
struct ProviderRequirement {
  std::string version;
  std::string hash;
};

struct ManifestOptions {
  /** Provider id to resolved version/hash; null means none are installed. */
  const std::map<std::string, ProviderRequirement>* providers = nullptr;
  /** Optional target capability manifest. Validation only runs when set. */
  std::string targetCapabilitiesPath;
  /** Optional export warnings (unresolved providers). */
  std::vector<std::string>* warnings = nullptr;
};

/**
 * Write `bank.json` and `requirements.json` for a staged bank. `variationAudio`
 * maps variationKey() to a path relative to the bank directory. Returns false
 * with an actionable error for layouts that cannot be represented yet (empty
 * layers, scatter spans, timeline events without segments) or when a selected
 * target capability manifest cannot satisfy the bank's requirements.
 */
bool writeBankManifest(const layout::LayoutBank& bank,
                       const std::filesystem::path& bankDirectory,
                       const std::map<std::string, std::string>& variationAudio,
                       std::string& error,
                       const ManifestOptions& options = {});

}  // namespace sprout::exporting

#pragma once

#include <filesystem>
#include <map>
#include <string>

#include "layout/layout.h"

namespace sprout::exporting {

/** Map key used by the stager: `<event>__<layer>__<variation>`. */
std::string variationKey(const std::string& eventSlug, const std::string& layerSlug,
                         const std::string& variationSlug);

/**
 * Write `bank.json` for a staged bank. `variationAudio` maps variationKey() to a
 * path relative to the bank directory. Returns false with an actionable error
 * for layouts that cannot be represented yet (empty layers, scatter spans,
 * timeline events without segments).
 */
bool writeBankManifest(const layout::LayoutBank& bank,
                       const std::filesystem::path& bankDirectory,
                       const std::map<std::string, std::string>& variationAudio,
                       std::string& error);

}  // namespace sprout::exporting

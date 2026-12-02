#pragma once

#include <string>

namespace sprout::exporter {

struct StagingResult {
  bool ok = false;
  std::string message;
};

/**
 * Render the selected bank (or the last bank) to build/export-staging.
 * The path can be overridden with SPROUT_STAGING_ROOT.
 */
StagingResult renderSelectedBankToStaging();

}  // namespace sprout::exporter

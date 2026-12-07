#pragma once

#include <string>

#include "export/report.h"

namespace sprout::exporter {

struct StagingResult {
  bool ok = false;
  std::string message;
  exporting::BankReport stats;
};

struct ExportResult {
  bool ok = false;
  std::string message;
};

/**
 * Render the selected bank (or the last bank) to build/export-staging.
 * The path can be overridden with SPROUT_STAGING_ROOT.
 */
StagingResult renderSelectedBankToStaging();

/**
 * Prompt for destination, bank subset, format and overwrite policy, then stage
 * and publish the selected banks. Only WAV is produced in this slice.
 */
ExportResult exportBanksInteractive();

/** Optional target capability manifest selected for export validation. */
std::string targetCapabilitiesPath();

/** Prompt for (or clear) the target capability manifest path. */
ExportResult setTargetCapabilitiesInteractive();

}  // namespace sprout::exporter

#pragma once

#include <string>

#include "export/report.h"
#include "providers/provider_catalog.h"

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

/**
 * Loaded state of the configured validation target for editor menus.
 * `configured` is true when a path is set; `loaded` is false when it is
 * unreadable, in which case `error` explains why.
 */
struct ValidationTarget {
  bool configured = false;
  bool loaded = false;
  std::string path;
  providers::Capabilities capabilities;
  std::string error;
};

ValidationTarget currentValidationTarget();

/** True unless a loaded target explicitly omits the standard FX type. */
bool standardFxSupported(const ValidationTarget& target, const std::string& type);

/** True unless a loaded target omits or pins a different provider version/hash. */
bool providerSupported(const ValidationTarget& target,
                       const providers::Provider& provider);

/** Prompt for (or clear) the target capability manifest path. */
ExportResult setTargetCapabilitiesInteractive();

}  // namespace sprout::exporter

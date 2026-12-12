#pragma once

#include <string>
#include <vector>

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

/** Non-interactive export request used by the workspace export page. */
struct ExportRequest {
  std::string destination;
  std::vector<std::string> banks;  // slugs; empty selects every bank
  bool overwrite = false;
};

/**
 * Stage, validate and publish the requested banks. Prepares stable ids first.
 * Existing bundle directories are only replaced when `overwrite` is true.
 */
ExportResult exportBanks(const ExportRequest& request);

/** Default destination root shown by the export page. */
std::string defaultExportDestination();

/** Prompt for an export destination folder; false when cancelled. */
bool chooseExportDestinationPath(std::string& destination);

/**
 * Loaded state of the configured runtime profile for editor menus.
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

/** One capability manifest installed in the per-user runtime-profiles folder. */
struct RuntimeProfileEntry {
  std::string path;
  std::string name;
  std::string kind;
  bool valid = false;
  std::string error;
};

/** Per-user folder for shareable runtime profiles. */
std::string runtimeProfilesDirectory();

/** Scan the runtime-profiles folder; invalid JSON is listed with its error. */
std::vector<RuntimeProfileEntry> discoverRuntimeProfiles();

/** True when the selected profile comes from a SPROUT_* environment variable. */
bool runtimeProfileFromEnvironment();

/**
 * Persist or clear the selected runtime profile path. An empty path clears all
 * configuration files; a non-empty path must point at a valid capability JSON.
 */
bool setRuntimeProfilePath(const std::string& path, std::string& error);

/** True unless a loaded profile explicitly omits the standard FX type. */
bool standardFxSupported(const ValidationTarget& target, const std::string& type);

/** True unless a loaded profile omits or pins a different provider version/hash. */
bool providerSupported(const ValidationTarget& target,
                       const providers::Provider& provider);

/** Prompt for (or clear) the runtime profile manifest path. */
ExportResult setTargetCapabilitiesInteractive();

}  // namespace sprout::exporter

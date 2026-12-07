#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "provider/SharedLibrary.h"
#include "sprout/provider.h"

namespace sprout::preview {

/** One platform binary declared by a provider manifest. */
struct ProviderBinary {
  std::string platform;
  std::string path;
  std::string hash;
};

/** One declared public parameter (normalized 0–1, PAR-16). */
struct ProviderParameter {
  std::string id;
  std::string label;
  double defaultValue = 0;
};

/** A provider package's manifest fields (PRV-1). */
struct ProviderManifest {
  std::string schemaVersion;
  std::string id;
  std::string name;
  std::string kind;  // "effect" or "source"
  std::string version;
  std::string description;
  int abiVersion = 0;
  int channelsIn = 0;
  int channelsOut = 0;
  int latencySamples = 0;
  double tailSeconds = 0;
  std::vector<ProviderBinary> binaries;
  std::vector<ProviderParameter> parameters;
};

/** The current platform key used by `provider.json` binaries[].platform. */
std::string providerPlatform();

/** Directories scanned for provider packages unless overridden. */
std::vector<std::filesystem::path> defaultProviderDirectories();

enum class ProviderIssueKind {
  None,
  InvalidManifest,
  DuplicateId,
  UnsupportedPlatform,
  BinaryMissing,
  BinaryOutsidePackage,
  HashMismatch,
  HashRequirementMismatch,
  LoadFailed,
  AbiMismatch,
  VersionMismatch,
  MissingProvider,
};

/** Stable, human-readable name for diagnostics and status JSON. */
const char* providerIssueName(ProviderIssueKind kind);

struct ProviderIssue {
  ProviderIssueKind kind = ProviderIssueKind::None;
  std::string providerId;
  std::string message;
};

struct ProviderPackage {
  ProviderManifest manifest;
  std::filesystem::path packageDirectory;
  std::filesystem::path binaryPath;
  std::string binaryHash;  // computed, equal to the manifest hash when verified
  bool hashVerified = false;
  bool usable = false;
  ProviderIssueKind issueKind = ProviderIssueKind::None;
  std::string issueMessage;
};

/** A provider id referenced by a bank (generator layer or extension FX). */
struct ProviderRequirement {
  std::string id;
  std::string context;
};

/**
 * Function pointers resolved from a loaded provider library. Keeping them in a
 * small struct lets the registry probe the ABI without exposing `dlsym`
 * details to the engine (PRV-4).
 */
struct ProviderFunctions {
  using AbiVersionFn = uint32_t (*)();
  using CreateFn = void* (*)(const sprout_provider_config*);
  using SetParameterFn = void (*)(void*, uint32_t, float);
  using DestroyFn = void (*)(void*);
  using EffectProcessFn = void (*)(void*, const float* const*, float* const*,
                                   uint32_t);
  using SourceProcessFn = int (*)(void*, float* const*, uint32_t);

  AbiVersionFn abiVersion = nullptr;
  CreateFn create = nullptr;
  SetParameterFn setParameter = nullptr;
  DestroyFn destroy = nullptr;
  EffectProcessFn processEffect = nullptr;
  SourceProcessFn processSource = nullptr;
};

class LoadedProvider {
 public:
  const ProviderManifest& manifest() const { return manifest_; }
  const ProviderFunctions& functions() const { return functions_; }
  uint32_t abiVersion() const { return abiVersion_; }
  bool isSource() const { return manifest_.kind == "source"; }

 private:
  friend class ProviderRegistry;

  ProviderManifest manifest_;
  ProviderFunctions functions_;
  uint32_t abiVersion_ = 0;
  std::shared_ptr<SharedLibrary> library_;
};

/**
 * Versioned, hash-pinned local provider registry (PRV-3, EXP-33).
 *
 * `scan()` reads manifests and verifies binary hashes but never loads code.
 * `resolve()` lazily opens the referenced library, probes the ABI and caches
 * the result. There is no hot reload: a new package requires a new registry
 * instance (or an explicit `rescan()`), which is what plugin reinstantiation
 * does in v1.
 */
class ProviderRegistry {
 public:
  explicit ProviderRegistry(
      std::vector<std::filesystem::path> directories = defaultProviderDirectories(),
      bool scanImmediately = true);

  /** Re-read manifests and drop cached library handles. */
  void rescan();

  const std::vector<ProviderIssue>& issues() const { return issues_; }
  const std::map<std::string, ProviderPackage>& packages() const {
    return packages_;
  }
  std::size_t loadedCount() const { return loaded_.size(); }
  std::string snapshotVersion() const;
  std::string snapshotHash() const { return snapshotHash_; }

  /** Resolve and verify a provider id, lazily loading its binary. */
  std::shared_ptr<const LoadedProvider> resolve(const std::string& id,
                                                std::string& error);

  /**
   * Resolve a provider referenced with an expected version and/or binary hash
   * (for example from `requirements.json` or a capability manifest).
   * Empty expected values are ignored.
   */
  std::shared_ptr<const LoadedProvider> resolve(const std::string& id,
                                                const std::string& version,
                                                const std::string& hash,
                                                std::string& error);

  /** Capability manifest for this preview instance (PRV-5). */
  nlohmann::json capabilitiesJson() const;
  nlohmann::json issuesJson() const;

 private:
  void scanOnce();
  void scanRoot(const std::filesystem::path& root);
  void addPackage(ProviderPackage package);
  void recordIssue(ProviderIssueKind kind, const std::string& providerId,
                   const std::string& message);
  bool loadPackage(const ProviderPackage& package,
                   std::shared_ptr<const LoadedProvider>& out,
                   std::string& error);
  void rebuildSnapshotHash();

  std::vector<std::filesystem::path> directories_;
  std::map<std::string, ProviderPackage> packages_;
  std::map<std::string, std::shared_ptr<const LoadedProvider>> loaded_;
  std::vector<ProviderIssue> issues_;
  std::string snapshotHash_;
};

/**
 * Read a bank and return the distinct provider ids it references. Generator
 * layers and extension FX are included; standard FX are not providers.
 */
bool collectProviderRequirements(const std::filesystem::path& bankPath,
                                 std::vector<ProviderRequirement>& requirements,
                                 std::string& error,
                                 const std::string& eventId = {});

}  // namespace sprout::preview

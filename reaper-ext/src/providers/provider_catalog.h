#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace sprout::providers {

/** One declared public provider parameter (PRV-1, PRV-2). */
struct Parameter {
  std::string id;
  std::string label;
  double defaultValue = 0;
};

/** One provider package discovered in the local registry. */
struct Provider {
  std::string id;
  std::string name;
  std::string kind;  // effect | source
  std::string version;
  int abiVersion = 0;
  std::vector<Parameter> parameters;
  /** Current-platform binary exists; hashes are verified by the runtime. */
  bool platformBinary = false;
  /** Current-platform hash when declared, otherwise the first declared hash. */
  std::string hash;
  std::map<std::string, std::string> platformHashes;
};

/** One provider reference in a capability manifest. */
struct CapabilityProvider {
  std::string id;
  std::string version;
  std::string hash;
};

/** A runtime/preview capability manifest (PRV-5). */
struct Capabilities {
  std::string name;
  std::string kind;
  std::vector<std::string> codecs;
  std::vector<std::string> standardFx;
  std::vector<CapabilityProvider> providers;
};

struct Catalog {
  std::map<std::string, Provider> providers;

  const Provider* find(const std::string& id) const;
};

/** `mac-arm64`, `win-x64`, etc. — matches provider.json binaries[].platform. */
std::string platformKey();

/** Explicit project/user provider directories (same contract as the runtime). */
std::vector<std::filesystem::path> defaultDirectories();

/**
 * Parse one provider.json without touching the binary. Invalid documents are
 * reported and never guessed at.
 */
bool parseManifest(const std::string& text, Provider& provider, std::string& error);

/**
 * Scan provider directories for `provider.json` packages. This never loads a
 * library: the authoring UI only needs ids, labels and declared parameters.
 */
Catalog scan(const std::vector<std::filesystem::path>& directories);

/** Parse a capability manifest from JSON text. */
bool parseCapabilities(const std::string& text, Capabilities& capabilities,
                       std::string& error);

/** Load a runtime/preview capability manifest from disk. */
bool loadCapabilitiesFile(const std::filesystem::path& path,
                          Capabilities& capabilities, std::string& error);

}  // namespace sprout::providers

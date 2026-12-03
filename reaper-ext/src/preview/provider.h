#pragma once

#include <string>
#include <vector>

#include "metadata/metadata.h"

namespace sprout::preview {

/** How faithfully a preview provider reproduces a canonical processor (EXP-18). */
enum class Fidelity { Exact, Approximate, Unsupported };

/**
 * Registered preview implementation kinds. VST and CLAP are deliberately absent:
 * an arbitrary plugin is never a preview provider (EXP-18, EXP-33).
 */
enum class ProviderKind { Stock, Jsfx, Cabbage };

/** One entry in the versioned, hash-pinned provider registry (SD-22). */
struct FxProvider {
  std::string id;             // stable provider id
  ProviderKind kind = ProviderKind::Stock;
  std::string canonicalType;  // a core FX-1 type this provider reproduces
  Fidelity fidelity = Fidelity::Unsupported;
  std::string tolerance;      // human-readable tolerance; empty when exact
  std::string loadName;       // stock plugin name, JSFX path or Cabbage provider id
  std::string matchName;      // substring to find in a REAPER FX name (e.g. "ReaEQ")
  std::string contentHash;    // FNV-1a of the fields above (hash-pinned)
};

struct FxMatch {
  bool found = false;
  FxProvider provider;
  Fidelity fidelity = Fidelity::Unsupported;
  std::string detail;
};

struct FxReport {
  std::string text;  // one line per processor
  int exact = 0;
  int approximate = 0;
  int unsupported = 0;

  bool hasUnsupported() const { return unsupported > 0; }
  int total() const { return exact + approximate + unsupported; }
};

/** Registry format version; bump when the descriptor meaning changes. */
std::string registryVersion();

/** Content hash of the default registry (version + every provider hash). */
std::string registryHash();

/** Hash of a provider's defining fields, used to pin it. */
std::string computeProviderHash(const FxProvider& provider);

/** Built-in stock providers: one per supported core type. */
const std::vector<FxProvider>& defaultProviders();

/** Recompute each provider's hash; reject entries that do not match their pin. */
bool verifyProviders(const std::vector<FxProvider>& providers, std::string& error);

/**
 * Map a canonical processor to its best registered provider. When several
 * providers cover the same type, the highest fidelity wins (exact before
 * approximate); unknown types are reported unsupported, never guessed.
 */
FxMatch matchFx(const metadata::FxSpec& processor,
                const std::vector<FxProvider>& providers = defaultProviders());

/** Map a whole chain and build a readable fidelity report. */
FxReport describeFx(const std::string& owner, const std::vector<metadata::FxSpec>& chain,
                    const std::vector<FxProvider>& providers = defaultProviders());

/**
 * Resolve a custom provider id (for example `cabbage.sprout-lowpass`) to a
 * registered provider. An unregistered id is unsupported and never loaded.
 */
FxMatch matchProviderById(const std::string& providerId,
                          const std::vector<FxProvider>& providers = defaultProviders());

/** Report custom extension FX against the registry (EXP-33). */
FxReport describeExtFx(const std::string& owner,
                       const std::vector<metadata::ExtFxSpec>& chain,
                       const std::vector<FxProvider>& providers = defaultProviders());

/** Physical preview-representation status for a chain (EXP-18, EXP-19). */
struct PreviewFxReport {
  std::string text;      // one line per processor plus unregistered FX
  int present = 0;       // provider's matchName found on the folder
  int missing = 0;       // provider known, but no matching FX on the folder
  int unsupported = 0;   // no registered provider for the processor
  int unregistered = 0;  // folder FX that match no registered provider

  int total() const { return present + missing + unsupported; }
};

/**
 * Classify the event/group folder's actual FX names against the canonical core
 * and extension chains. This never loads a plugin: it reads REAPER FX names,
 * matches the registry's `matchName`, and reports present / missing /
 * unsupported, plus any unregistered folder FX (arbitrary VST/CLAP are
 * reported, never used).
 */
PreviewFxReport classifyPreviewFx(const std::string& owner,
                                  const std::vector<metadata::FxSpec>& chain,
                                  const std::vector<metadata::ExtFxSpec>& extChain,
                                  const std::vector<std::string>& folderFxNames,
                                  const std::vector<FxProvider>& providers = defaultProviders());

std::string fidelityName(Fidelity fidelity);
std::string kindName(ProviderKind kind);

}  // namespace sprout::preview

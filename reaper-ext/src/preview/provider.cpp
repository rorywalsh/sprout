#include "preview/provider.h"

#include <cstdint>
#include <iomanip>
#include <sstream>

namespace sprout::preview {
namespace {

std::string fnvHex(const std::string& text) {
  std::uint64_t hash = 1469598103934665603ULL;
  for (const unsigned char character : text) {
    hash ^= character;
    hash *= 1099511628211ULL;
  }

  std::ostringstream out;
  out << std::hex << std::setw(16) << std::setfill('0') << hash;
  return out.str();
}

int fidelityRank(Fidelity fidelity) {
  switch (fidelity) {
    case Fidelity::Exact:
      return 2;
    case Fidelity::Approximate:
      return 1;
    default:
      return 0;
  }
}

FxProvider stockProvider(const char* id, const char* type, const char* tolerance,
                         const char* loadName) {
  FxProvider provider;
  provider.id = id;
  provider.kind = ProviderKind::Stock;
  provider.canonicalType = type;
  provider.fidelity = Fidelity::Approximate;
  provider.tolerance = tolerance;
  provider.loadName = loadName;
  provider.contentHash = computeProviderHash(provider);
  return provider;
}

}  // namespace

std::string registryVersion() { return "1"; }

std::string computeProviderHash(const FxProvider& provider) {
  std::ostringstream canonical;
  canonical << provider.id << '|' << static_cast<int>(provider.kind) << '|'
            << provider.canonicalType << '|' << static_cast<int>(provider.fidelity) << '|'
            << provider.tolerance << '|' << provider.loadName;
  return fnvHex(canonical.str());
}

const std::vector<FxProvider>& defaultProviders() {
  static const std::vector<FxProvider> providers = [] {
    // Stock REAPER plugins approximate the canonical processors. The mapping is
    // intentionally approximate: ReaEQ's band/Q model does not equal every
    // canonical filter, and ReaComp/ReaDelay expose their own parameter sets.
    return std::vector<FxProvider>{
        stockProvider("stock.reaeq.gain", "gain", "ReaEQ band gain; within 0.1 dB",
                      "ReaEQ"),
        stockProvider("stock.reaeq.lowpass", "lowpass",
                      "ReaEQ band; Q/bandwidth mapping differs", "ReaEQ"),
        stockProvider("stock.reaeq.highpass", "highpass",
                      "ReaEQ band; Q/bandwidth mapping differs", "ReaEQ"),
        stockProvider("stock.reaeq.bandpass", "bandpass",
                      "ReaEQ band; Q/bandwidth mapping differs", "ReaEQ"),
        stockProvider("stock.reaeq.peaking", "peaking",
                      "ReaEQ band; Q/bandwidth mapping differs", "ReaEQ"),
        stockProvider("stock.reaeq.lowshelf", "lowshelf",
                      "ReaEQ shelf; corner/Q mapping differs", "ReaEQ"),
        stockProvider("stock.reaeq.highshelf", "highshelf",
                      "ReaEQ shelf; corner/Q mapping differs", "ReaEQ"),
        stockProvider("stock.reacomp.compressor", "compressor",
                      "ReaComp; attack/release/knee approximated", "ReaComp"),
        stockProvider("stock.readelay.delay", "delay",
                      "ReaDelay; feedback/mix mapping differs", "ReaDelay"),
    };
  }();
  return providers;
}

std::string registryHash() {
  std::ostringstream joined;
  joined << registryVersion();
  for (const FxProvider& provider : defaultProviders()) {
    joined << ';' << provider.contentHash;
  }
  return fnvHex(joined.str());
}

bool verifyProviders(const std::vector<FxProvider>& providers, std::string& error) {
  error.clear();
  for (const FxProvider& provider : providers) {
    if (provider.contentHash.empty()) {
      error = "provider \"" + provider.id + "\" has no content hash";
      return false;
    }
    if (computeProviderHash(provider) != provider.contentHash) {
      error = "provider \"" + provider.id + "\" does not match its pinned hash";
      return false;
    }
  }
  return true;
}

FxMatch matchFx(const metadata::FxSpec& processor,
                const std::vector<FxProvider>& providers) {
  FxMatch best;
  best.detail = "no registered provider for type \"" + processor.type + "\"";

  for (const FxProvider& provider : providers) {
    if (provider.canonicalType != processor.type) continue;
    if (!best.found || fidelityRank(provider.fidelity) > fidelityRank(best.fidelity)) {
      best.found = true;
      best.provider = provider;
      best.fidelity = provider.fidelity;
      best.detail = provider.id;
    }
  }

  return best;
}

FxReport describeFx(const std::string& owner, const std::vector<metadata::FxSpec>& chain,
                    const std::vector<FxProvider>& providers) {
  FxReport report;
  std::ostringstream text;

  for (const metadata::FxSpec& processor : chain) {
    const FxMatch match = matchFx(processor, providers);
    text << owner << ": " << processor.id << " (" << processor.type << ") -> ";
    if (!match.found) {
      text << "unsupported (" << match.detail << ")";
      report.unsupported += 1;
    } else {
      text << match.provider.id << " [" << kindName(match.provider.kind) << ", "
           << fidelityName(match.fidelity) << "]";
      if (!match.provider.tolerance.empty()) text << " " << match.provider.tolerance;
      if (match.fidelity == Fidelity::Exact) {
        report.exact += 1;
      } else if (match.fidelity == Fidelity::Approximate) {
        report.approximate += 1;
      } else {
        report.unsupported += 1;
      }
    }
    text << "\n";
  }

  report.text = text.str();
  return report;
}

FxMatch matchProviderById(const std::string& providerId,
                          const std::vector<FxProvider>& providers) {
  FxMatch match;
  match.detail = "unregistered provider \"" + providerId + "\"";

  for (const FxProvider& provider : providers) {
    if (provider.id != providerId) continue;
    match.found = true;
    match.provider = provider;
    match.fidelity = provider.fidelity;
    match.detail = provider.id;
    break;
  }

  return match;
}

FxReport describeExtFx(const std::string& owner,
                       const std::vector<metadata::ExtFxSpec>& chain,
                       const std::vector<FxProvider>& providers) {
  FxReport report;
  std::ostringstream text;

  for (const metadata::ExtFxSpec& processor : chain) {
    const FxMatch match = matchProviderById(processor.provider, providers);
    text << owner << ": " << processor.id << " (" << processor.vendor << "/"
         << processor.provider << ") -> ";
    if (!match.found) {
      text << "unsupported (" << match.detail << ")";
      report.unsupported += 1;
    } else {
      text << match.provider.id << " [" << kindName(match.provider.kind) << ", "
           << fidelityName(match.fidelity) << "]";
      if (!match.provider.tolerance.empty()) text << " " << match.provider.tolerance;
      if (match.fidelity == Fidelity::Exact) {
        report.exact += 1;
      } else if (match.fidelity == Fidelity::Approximate) {
        report.approximate += 1;
      } else {
        report.unsupported += 1;
      }
    }
    text << "\n";
  }

  report.text = text.str();
  return report;
}

std::string fidelityName(Fidelity fidelity) {
  switch (fidelity) {
    case Fidelity::Exact:
      return "exact";
    case Fidelity::Approximate:
      return "approximate";
    default:
      return "unsupported";
  }
}

std::string kindName(ProviderKind kind) {
  switch (kind) {
    case ProviderKind::Jsfx:
      return "jsfx";
    case ProviderKind::Cabbage:
      return "cabbage";
    default:
      return "stock";
  }
}

}  // namespace sprout::preview

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Engine.h"
#include "audio/StandardFx.h"
#include "provider/ProviderRegistry.h"

namespace sprout::preview {

/** Ordered event/group FX chain, including standard processors and providers. */
class FxChain {
 public:
  FxChain() = default;
  ~FxChain();

  FxChain(const FxChain&) = delete;
  FxChain& operator=(const FxChain&) = delete;
  FxChain(FxChain&&) noexcept = default;
  FxChain& operator=(FxChain&&) noexcept = default;

  bool prepare(const std::vector<FxSpec>& specs, ProviderRegistry* registry,
               double sampleRate, uint32_t maxBlockSize,
               std::vector<std::string>& errors);

  void process(float* left, float* right, uint32_t frames);
  void reset();

  bool setStandardParam(const std::string& fxId, const std::string& name,
                        double value);
  bool setProviderParam(const std::string& fxId, const std::string& parameterId,
                        float value);

  const ProviderManifest* providerManifest(const std::string& fxId) const;
  std::string processorLabel(const std::string& fxId) const;
  bool hasProcessor(const std::string& fxId) const;

 private:
  struct Processor {
    FxSpec spec;
    std::shared_ptr<const LoadedProvider> provider;
    void* instance = nullptr;
    StandardFx standard;
  };

  void destroy();

  std::vector<Processor> processors_;
};

}  // namespace sprout::preview

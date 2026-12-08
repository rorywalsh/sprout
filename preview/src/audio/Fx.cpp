#include "audio/Fx.h"

#include <algorithm>

namespace sprout::preview {
namespace {

int providerParamIndex(const ProviderManifest& manifest,
                       const std::string& parameterId) {
  for (std::size_t index = 0; index < manifest.parameters.size(); index += 1) {
    if (manifest.parameters[index].id == parameterId) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

}  // namespace

FxChain::~FxChain() { destroy(); }

void FxChain::destroy() {
  for (Processor& processor : processors_) {
    if (processor.provider != nullptr && processor.instance != nullptr) {
      const auto& functions = processor.provider->functions();
      if (functions.destroy != nullptr) functions.destroy(processor.instance);
      processor.instance = nullptr;
    }
  }
  processors_.clear();
}

bool FxChain::prepare(const std::vector<FxSpec>& specs,
                      ProviderRegistry* registry, double sampleRate,
                      uint32_t maxBlockSize, std::vector<std::string>& errors) {
  destroy();
  for (const FxSpec& spec : specs) {
    Processor processor;
    processor.spec = spec;

    if (spec.provider) {
      if (registry == nullptr) {
        errors.push_back("provider FX \"" + spec.id +
                         "\" has no provider registry");
        continue;
      }

      std::string providerError;
      processor.provider = registry->resolve(spec.providerId, providerError);
      if (processor.provider == nullptr) {
        errors.push_back("provider FX \"" + spec.id + "\" (" + spec.providerId +
                         "): " + providerError);
        continue;
      }
      if (processor.provider->isSource()) {
        errors.push_back("provider FX \"" + spec.id + "\" resolves to a source");
        continue;
      }
      const auto& manifest = processor.provider->manifest();
      if (manifest.channelsIn != 2 || manifest.channelsOut != 2) {
        errors.push_back("provider FX \"" + spec.id +
                         "\" does not expose stereo 2-in/2-out");
        continue;
      }

      const auto& functions = processor.provider->functions();
      if (functions.create == nullptr || functions.processEffect == nullptr ||
          functions.destroy == nullptr) {
        errors.push_back("provider FX \"" + spec.id +
                         "\" is missing effect entry points");
        continue;
      }

      sprout_provider_config config = sprout_provider_config_default();
      config.sample_rate = sampleRate;
      config.max_block_size = maxBlockSize;
      config.input_channels = 2;
      config.output_channels = 2;
      config.parameter_count =
          static_cast<uint32_t>(manifest.parameters.size());
      config.seed = 0;
      processor.instance = functions.create(&config);
      if (processor.instance == nullptr) {
        errors.push_back("provider FX \"" + spec.id + "\" failed to create");
        continue;
      }

      if (functions.setParameter != nullptr) {
        for (const auto& parameter : spec.params) {
          const int index = providerParamIndex(manifest, parameter.first);
          if (index < 0) {
            errors.push_back("provider FX \"" + spec.id +
                             "\" has no parameter \"" + parameter.first + "\"");
            continue;
          }
          functions.setParameter(processor.instance,
                                 static_cast<uint32_t>(index),
                                 static_cast<float>(parameter.second));
        }
      }
    } else {
      std::string standardError;
      if (!processor.standard.prepare(spec.type, spec.params, sampleRate,
                                      maxBlockSize, standardError)) {
        errors.push_back("standard FX \"" + spec.id + "\": " + standardError);
        continue;
      }
    }

    processors_.push_back(std::move(processor));
  }
  return true;
}

void FxChain::process(float* left, float* right, uint32_t frames) {
  for (Processor& processor : processors_) {
    if (processor.spec.bypass) continue;
    if (processor.provider != nullptr && processor.instance != nullptr) {
      float* output[2] = {left, right};
      const float* input[2] = {left, right};
      processor.provider->functions().processEffect(processor.instance, input,
                                                    output, frames);
    } else {
      processor.standard.process(left, right, frames);
    }
  }
}

void FxChain::reset() {
  for (Processor& processor : processors_) processor.standard.reset();
}

bool FxChain::setStandardParam(const std::string& fxId,
                               const std::string& name, double value) {
  for (Processor& processor : processors_) {
    if (processor.spec.id != fxId || processor.provider != nullptr) continue;
    processor.standard.setParam(name, value);
    return true;
  }
  return false;
}

bool FxChain::setProviderParam(const std::string& fxId,
                               const std::string& parameterId, float value) {
  for (Processor& processor : processors_) {
    if (processor.spec.id != fxId || processor.provider == nullptr ||
        processor.instance == nullptr) {
      continue;
    }
    const auto& functions = processor.provider->functions();
    if (functions.setParameter == nullptr) return false;
    const int index =
        providerParamIndex(processor.provider->manifest(), parameterId);
    if (index < 0) return false;
    functions.setParameter(processor.instance, static_cast<uint32_t>(index),
                           value);
    return true;
  }
  return false;
}

const ProviderManifest* FxChain::providerManifest(
    const std::string& fxId) const {
  for (const Processor& processor : processors_) {
    if (processor.spec.id == fxId && processor.provider != nullptr) {
      return &processor.provider->manifest();
    }
  }
  return nullptr;
}

bool FxChain::hasProcessor(const std::string& fxId) const {
  return std::any_of(processors_.begin(), processors_.end(),
                     [&fxId](const Processor& processor) {
                       return processor.spec.id == fxId;
                     });
}

std::string FxChain::processorLabel(const std::string& fxId) const {
  for (const Processor& processor : processors_) {
    if (processor.spec.id != fxId) continue;
    if (processor.provider != nullptr) return processor.provider->manifest().name;
    return processor.spec.type;
  }
  return fxId;
}

}  // namespace sprout::preview

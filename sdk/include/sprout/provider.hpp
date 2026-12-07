#pragma once

#include <new>

#include "sprout/provider.h"

namespace sprout {

/**
 * Convenience base class for C++ providers. The C ABI in provider.h remains
 * canonical; this class only removes boilerplate from provider implementations.
 */
class Provider {
 public:
  virtual ~Provider() = default;

  /** Validate the config and reset all state. Called off the audio thread. */
  virtual bool prepare(const sprout_provider_config& config) = 0;

  /** Called at block boundaries with a normalized 0..1 value. */
  virtual void setParameter(uint32_t index, float value) = 0;

  /** Effect providers override this. */
  virtual void processEffect(const float* const*, float* const*, uint32_t) {}

  /** Source providers override this; return 0 when the one-shot finishes. */
  virtual int processSource(float* const*, uint32_t) { return 0; }
};

/** Validate the host config and construct a provider instance, or return NULL. */
template <typename ProviderType>
void* makeProvider(const sprout_provider_config* config) {
  if (config == nullptr) return nullptr;
  if (config->abi_version != SPROUT_PROVIDER_ABI_VERSION) return nullptr;
  if (config->struct_size < (uint32_t)sizeof(sprout_provider_config)) return nullptr;
  if (config->sample_rate <= 0.0 || config->max_block_size == 0) return nullptr;

  auto* provider = new (std::nothrow) ProviderType();
  if (provider == nullptr) return nullptr;

  if (!provider->prepare(*config)) {
    delete provider;
    return nullptr;
  }

  return provider;
}

}  // namespace sprout

#define SPROUT_PROVIDER_COMMON(ProviderType)                                                  \
  extern "C" SPROUT_PROVIDER_API uint32_t sprout_provider_abi_version(void) {                 \
    return SPROUT_PROVIDER_ABI_VERSION;                                                       \
  }                                                                                           \
  extern "C" SPROUT_PROVIDER_API void* sprout_provider_create(                                \
      const sprout_provider_config* config) {                                                 \
    return ::sprout::makeProvider<ProviderType>(config);                                      \
  }                                                                                           \
  extern "C" SPROUT_PROVIDER_API void sprout_provider_set_param(void* instance,               \
                                                                 uint32_t index,              \
                                                                 float value) {               \
    if (instance != nullptr) {                                                                \
      static_cast<ProviderType*>(instance)->setParameter(index, value);                       \
    }                                                                                         \
  }                                                                                           \
  extern "C" SPROUT_PROVIDER_API void sprout_provider_destroy(void* instance) {               \
    delete static_cast<ProviderType*>(instance);                                              \
  }

/** Export the common lifecycle plus the effect process entry point. */
#define SPROUT_EFFECT_PROVIDER(ProviderType)                                                  \
  SPROUT_PROVIDER_COMMON(ProviderType)                                                        \
  extern "C" SPROUT_PROVIDER_API void sprout_effect_process(                                  \
      void* instance, const float* const* input, float* const* output, uint32_t frames) {     \
    if (instance != nullptr) {                                                                \
      static_cast<ProviderType*>(instance)->processEffect(input, output, frames);             \
    }                                                                                         \
  }

/** Export the common lifecycle plus the source process entry point. */
#define SPROUT_SOURCE_PROVIDER(ProviderType)                                                  \
  SPROUT_PROVIDER_COMMON(ProviderType)                                                        \
  extern "C" SPROUT_PROVIDER_API int sprout_source_process(void* instance,                    \
                                                            float* const* output,             \
                                                            uint32_t frames) {                 \
    return instance != nullptr ? static_cast<ProviderType*>(instance)->processSource(output,  \
                                                                                      frames) \
                               : 0;                                                           \
  }

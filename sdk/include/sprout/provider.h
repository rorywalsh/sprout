#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Native provider ABI version. Bump only for breaking ABI changes. */
#define SPROUT_PROVIDER_ABI_VERSION 1u

#if defined(_WIN32)
#if defined(SPROUT_PROVIDER_BUILD)
#define SPROUT_PROVIDER_API __declspec(dllexport)
#else
#define SPROUT_PROVIDER_API __declspec(dllimport)
#endif
#else
#define SPROUT_PROVIDER_API __attribute__((visibility("default")))
#endif

/**
 * Fixed host-to-provider configuration. The layout is static; only the values
 * vary per instance. Provider-specific parameters are set with
 * sprout_provider_set_param(), never stored in this struct.
 *
 * The host sets `abi_version` and `struct_size`, then the remaining fields.
 * `struct_size` allows additive fields in a future host without breaking an
 * older provider. A provider must reject a config whose size is too small for
 * the fields it requires.
 */
typedef struct sprout_provider_config {
  uint32_t abi_version;
  uint32_t struct_size;
  double sample_rate;
  uint32_t max_block_size;
  uint32_t input_channels;
  uint32_t output_channels;
  uint32_t parameter_count;
  uint64_t seed;
} sprout_provider_config;

/** A zero-initialised config with the ABI version and struct size filled in. */
static inline sprout_provider_config sprout_provider_config_default(void) {
  sprout_provider_config config;
  config.abi_version = SPROUT_PROVIDER_ABI_VERSION;
  config.struct_size = (uint32_t)sizeof(sprout_provider_config);
  config.sample_rate = 0.0;
  config.max_block_size = 0;
  config.input_channels = 0;
  config.output_channels = 0;
  config.parameter_count = 0;
  config.seed = 0;
  return config;
}

/** Return the ABI version compiled into this provider binary. */
SPROUT_PROVIDER_API uint32_t sprout_provider_abi_version(void);

/**
 * Create one provider instance. Returns NULL when the config is incompatible
 * (wrong ABI, unsupported channels, invalid sample rate, wrong parameter count)
 * or when allocation fails. Must be called off the audio thread.
 */
SPROUT_PROVIDER_API void* sprout_provider_create(const sprout_provider_config* config);

/**
 * Set a public parameter by manifest index. Values are normalized 0..1 and
 * should be delivered at audio block boundaries. The provider owns smoothing.
 */
SPROUT_PROVIDER_API void sprout_provider_set_param(void* instance, uint32_t index, float value);

/** Destroy an instance. Passing NULL is a no-op. */
SPROUT_PROVIDER_API void sprout_provider_destroy(void* instance);

/**
 * Effect provider render callback. `input` and `output` each contain the
 * configured channel count. Must not allocate, lock or perform file I/O.
 */
SPROUT_PROVIDER_API void sprout_effect_process(void* instance, const float* const* input,
                                               float* const* output, uint32_t frames);

/**
 * Source provider render callback. Writes `frames` samples to `output`. Returns
 * 1 while more audio remains, or 0 when the one-shot finished during this block.
 * The host must still use the returned audio from the finishing block, then
 * destroy the instance. Must not allocate, lock or perform file I/O.
 */
SPROUT_PROVIDER_API int sprout_source_process(void* instance, float* const* output,
                                              uint32_t frames);

#ifdef __cplusplus
}
#endif

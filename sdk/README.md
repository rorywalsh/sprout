# Sprout provider SDK

Native effect and source providers for the Sprout Player plugin and game adapters. The SDK is
deliberately small: a C ABI, a manifest format, and an optional C++ helper. It has no dependency on
Lattice, REAPER or the preview plugin.

The bank never contains provider code, paths or opaque state. It stores only a stable provider id and
declared public parameter values (`spec.md` PRV-1…PRV-8).

## Layout

| Path | Purpose |
| :--- | :--- |
| `include/sprout/provider.h` | Canonical C ABI |
| `include/sprout/provider.hpp` | Optional C++ base class and export macros |
| `examples/gain-effect/` | Stereo insert effect |
| `examples/multi-filter/` | Two-stage high-pass + low-pass stereo filter |
| `examples/donkey-source/` | One-shot procedural source |
| `tests/host_harness.cpp` | ABI, lifecycle and determinism checks |

## Build

```sh
cmake -S sdk -B build/sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build/sdk --config Release
ctest --test-dir build/sdk -C Release --output-on-failure
```

The examples build as shared libraries. The harnesses link one provider each because every provider
exports the same lifecycle symbols.

## Lifecycle

```c
sprout_provider_config config = sprout_provider_config_default();
config.sample_rate = 48000.0;
config.max_block_size = 512;
config.input_channels = 2;   // 0 for a source
config.output_channels = 2;
config.parameter_count = 1;  // from the provider manifest
config.seed = 0;             // source providers use a deterministic seed

void* instance = sprout_provider_create(&config);
sprout_provider_set_param(instance, 0, 0.5f);
sprout_effect_process(instance, input, output, frames);
sprout_provider_destroy(instance);
```

- Create and destroy off the audio thread.
- `process` must not allocate, lock or perform file I/O.
- Parameters arrive by manifest index at block boundaries. Values are normalized 0–1 and the provider
  owns smoothing.
- `sprout_source_process` returns `1` while audio remains and `0` when the one-shot finished during
  that block. The host still plays the returned block, then destroys the instance.
- `destroy(NULL)` is a no-op.
- If sample rate, block size or channel counts change, destroy and recreate the instance.

## C++ helper

Implement `sprout::Provider`, then export it:

```cpp
class MyEffect final : public sprout::Provider {
 public:
  bool prepare(const sprout_provider_config& config) override;
  void setParameter(uint32_t index, float value) override;
  void processEffect(const float* const*, float* const*, uint32_t) override;
};

SPROUT_EFFECT_PROVIDER(MyEffect)
```

Use `SPROUT_SOURCE_PROVIDER(MySource)` for a source. Implement `processSource` and return `0` when
finished. Build the provider with `SPROUT_PROVIDER_BUILD` so the Windows DLL exports its symbols.

## Packaging

A provider package contains `provider.json` (validated by `schema/provider.schema.json`), the binaries
for each platform, and a content hash per binary. The local registry owns that package; the bank never
does. See `docs/implementer-guide.md` and `schema/examples/providers/`.

The SDK examples can be packaged and installed into the per-user provider registry:

```sh
pnpm providers:install
```

This writes `sprout.example.gain`, `sprout.example.multi_filter` and `sprout.example.donkey`
into `%APPDATA%\Sprout\providers` on Windows (or the equivalent per-user directory on macOS/Linux),
with manifests generated from the actual built binary hashes. Restart REAPER/reinstantiate the
preview plugin after installing new providers; v1 has no hot reload.

## v1 limits

- Action-only, one-shot generator sources.
- No seeking, looping or offline baking.
- No hot reload: a new provider binary requires plugin reinstantiation.
- Native providers are trusted local code in v1; there is no sandbox.

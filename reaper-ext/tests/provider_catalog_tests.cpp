#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "providers/provider_catalog.h"

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      g_failures += 1;                                                         \
    }                                                                          \
  } while (0)

struct TempDirectory {
  fs::path path;
  ~TempDirectory() {
    std::error_code code;
    fs::remove_all(path, code);
  }
};

const char* kManifest = R"({
  "schemaVersion": "1.0.0",
  "id": "acme.tape",
  "name": "Acme Tape",
  "kind": "effect",
  "version": "1.2.0",
  "abiVersion": 1,
  "binaries": [
    { "platform": "PLATFORM", "path": "bin/plugin.bin", "hash": "sha256:0000000000000000000000000000000000000000000000000000000000000000" }
  ],
  "channels": { "in": 2, "out": 2 },
  "parameters": [
    { "id": "drive", "label": "Drive", "default": 0.4 },
    { "id": "tone", "label": "Tone", "default": 0.5 }
  ]
})";

std::string manifestFor(const std::string& platform,
                        const std::string& id = "acme.tape") {
  std::string text(kManifest);
  const std::size_t at = text.find("PLATFORM");
  if (at != std::string::npos) text.replace(at, 8, platform);
  if (id != "acme.tape") {
    const std::size_t idAt = text.find("acme.tape");
    if (idAt != std::string::npos) text.replace(idAt, 9, id);
  }
  return text;
}

void writeFile(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream stream(path, std::ios::binary);
  stream << text;
}

void testParseManifest() {
  sprout::providers::Provider provider;
  std::string error;
  CHECK(sprout::providers::parseManifest(manifestFor("mac-arm64"), provider, error));
  CHECK(error.empty());
  CHECK(provider.id == "acme.tape");
  CHECK(provider.name == "Acme Tape");
  CHECK(provider.kind == "effect");
  CHECK(provider.version == "1.2.0");
  CHECK(provider.abiVersion == 1);
  CHECK(provider.parameters.size() == 2);
  CHECK(provider.parameters[0].id == "drive");
  CHECK(provider.parameters[0].label == "Drive");
  CHECK(provider.parameters[0].defaultValue == 0.4);
  CHECK(provider.hash.rfind("sha256:", 0) == 0);
  CHECK(provider.hash.size() == 71);

  CHECK(!sprout::providers::parseManifest(
      R"({"id":"Acme.tape","name":"x","kind":"effect","version":"1.0.0","abiVersion":1,"binaries":[],"parameters":[]})",
      provider, error));
  CHECK(!error.empty());

  CHECK(!sprout::providers::parseManifest(
      R"({"id":"acme","name":"x","kind":"nope","version":"1.0.0","abiVersion":1,"binaries":[{"platform":"win-x64","path":"x"}],"parameters":[]})",
      provider, error));

  CHECK(!sprout::providers::parseManifest(
      R"({"id":"acme","name":"x","kind":"effect","version":"1.0.0","abiVersion":1,"binaries":[{"platform":"win-x64","path":"x"}],"parameters":[{"id":"drive","label":"Drive","default":2}]})",
      provider, error));
}

void testScan() {
  const auto stamp =
      std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirectory temporary{
      fs::temp_directory_path() / ("sprout-provider-catalog-" +
                                   std::to_string(stamp))};

  const fs::path package = temporary.path / "acme-tape";
  writeFile(package / "provider.json", manifestFor(sprout::providers::platformKey()));
  writeFile(package / "bin" / "plugin.bin", "provider");

  const fs::path missing = temporary.path / "missing-binary";
  writeFile(missing / "provider.json",
            manifestFor(sprout::providers::platformKey(), "acme.missing"));

  const sprout::providers::Catalog catalog =
      sprout::providers::scan({temporary.path});
  CHECK(catalog.providers.size() == 2);
  const sprout::providers::Provider* provider = catalog.find("acme.tape");
  CHECK(provider != nullptr);
  if (provider != nullptr) {
    CHECK(provider->platformBinary);
    CHECK(provider->parameters.size() == 2);
  }
  const sprout::providers::Provider* unavailable = catalog.find("acme.missing");
  CHECK(unavailable != nullptr);
  if (unavailable != nullptr) {
    CHECK(!unavailable->platformBinary);
  }
}

void testExamplePackages() {
  const sprout::providers::Catalog catalog =
      sprout::providers::scan({fs::path(SPROUT_PROVIDER_EXAMPLES_DIR)});
  CHECK(catalog.providers.size() == 2);
  const sprout::providers::Provider* tape = catalog.find("acme.tape");
  CHECK(tape != nullptr);
  if (tape != nullptr) {
    CHECK(tape->kind == "effect");
    CHECK(tape->parameters.size() == 2);
    // The examples declare metadata only; no binary is installed.
    CHECK(!tape->platformBinary);
  }
  const sprout::providers::Provider* donkey = catalog.find("cats.donkey");
  CHECK(donkey != nullptr);
  if (donkey != nullptr) {
    CHECK(donkey->kind == "source");
    CHECK(donkey->parameters.size() == 2);
  }
}

void testCapabilities() {
  const fs::path examples = SPROUT_CAPABILITY_EXAMPLES_DIR;

  sprout::providers::Capabilities preview;
  std::string error;
  CHECK(sprout::providers::loadCapabilitiesFile(
      examples / "preview-registry.json", preview, error));
  CHECK(error.empty());
  CHECK(preview.name == "Sprout Preview");
  CHECK(preview.kind == "preview");
  CHECK(preview.codecs.size() == 2);
  CHECK(preview.standardFx.size() == 2);
  CHECK(preview.providers.size() == 2);
  CHECK(preview.providers[0].id == "acme.tape");
  CHECK(preview.providers[0].version == "1.2.0");
  CHECK(preview.providers[0].hash.rfind("sha256:", 0) == 0);

  sprout::providers::Capabilities zero;
  CHECK(sprout::providers::loadCapabilitiesFile(
      examples / "zero-fx-runtime.json", zero, error));
  CHECK(error.empty());
  CHECK(zero.standardFx.empty());
  CHECK(zero.providers.empty());

  CHECK(!sprout::providers::parseCapabilities(
      R"({"codecs":["wav"],"standardFx":[],"providers":[{"id":"x"}]})",
      preview, error));
  CHECK(!error.empty());
}

void testAlternatePlatform() {
  sprout::providers::Provider provider;
  std::string error;
  CHECK(sprout::providers::parseManifest(manifestFor("linux-x64"), provider, error));
  CHECK(provider.id == "acme.tape");
  // Parsing alone does not resolve binaries for the current platform.
  CHECK(!provider.platformBinary);
}

}  // namespace

int main() {
  testParseManifest();
  testScan();
  testExamplePackages();
  testCapabilities();
  testAlternatePlatform();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d provider catalog check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("provider catalog tests passed\n");
  return 0;
}

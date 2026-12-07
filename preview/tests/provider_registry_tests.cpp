// T104 — provider registry loader: manifest scan, hash verification, lazy
// library loading, ABI probing and diagnostics (PRV-3, EXP-18, EXP-33).

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "provider/ProviderRegistry.h"
#include "provider/Sha256.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      failures += 1;                                                           \
    }                                                                          \
  } while (0)

struct TempDirectory {
  fs::path path;
  ~TempDirectory() {
    std::error_code code;
    fs::remove_all(path, code);
  }
};

fs::path createPackage(const fs::path& root, const std::string& directoryName,
                       const fs::path& library, const std::string& id,
                       int abiVersion, const std::string& hashOverride = {},
                       const std::string& version = "1.0.0",
                       const std::string& platformOverride = {}) {
  const fs::path packageDirectory = root / directoryName;
  fs::create_directories(packageDirectory);

  const fs::path binaryPath = packageDirectory / library.filename();
  fs::copy_file(library, binaryPath, fs::copy_options::overwrite_existing);

  std::string hashError;
  const std::string computed = sprout::preview::sha256File(binaryPath, hashError);
  const std::string hash =
      hashOverride.empty() ? "sha256:" + computed : hashOverride;

  nlohmann::json manifest;
  manifest["schemaVersion"] = "1.0.0";
  manifest["id"] = id;
  manifest["name"] = id;
  manifest["kind"] = "effect";
  manifest["version"] = version;
  manifest["abiVersion"] = abiVersion;
  manifest["binaries"] = nlohmann::json::array();
  manifest["binaries"].push_back(
      {{"platform", platformOverride.empty()
                        ? sprout::preview::providerPlatform()
                        : platformOverride},
       {"path", binaryPath.filename().string()},
       {"hash", hash}});
  manifest["channels"] = {{"in", 2}, {"out", 2}};
  manifest["parameters"] = nlohmann::json::array();
  manifest["parameters"].push_back(
      {{"id", "gain"}, {"label", "Gain"}, {"default", 0.5}});

  std::ofstream stream(packageDirectory / "provider.json");
  stream << manifest.dump(2) << '\n';
  return packageDirectory;
}

bool hasIssue(const sprout::preview::ProviderRegistry& registry,
              sprout::preview::ProviderIssueKind kind,
              const std::string& id) {
  for (const auto& issue : registry.issues()) {
    if (issue.kind == kind && issue.providerId == id) return true;
  }
  return false;
}

bool capabilitiesContain(const nlohmann::json& capabilities,
                         const std::string& id) {
  if (!capabilities.contains("providers") ||
      !capabilities["providers"].is_array()) {
    return false;
  }
  for (const auto& provider : capabilities["providers"]) {
    if (provider.value("id", "") == id) return true;
  }
  return false;
}

}  // namespace

int main() {
  CHECK(sprout::preview::sha256Hex("abc", 3) ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sprout::preview::sha256Hex("", 0) ==
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

  const auto stamp =
      std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirectory temporary{
      fs::temp_directory_path() /
      ("sprout-provider-registry-" + std::to_string(stamp))};
  fs::create_directories(temporary.path);

  // Bank requirements cover generator layers and extension FX.
  const fs::path bankDirectory = temporary.path / "bank";
  fs::create_directories(bankDirectory);
  {
    std::ofstream bankStream(bankDirectory / "bank.json");
    bankStream << R"({
      "schemaVersion": "1.0.0",
      "bankId": "registry_test",
      "name": "Registry test",
      "events": [{
        "id": "evt_test",
        "name": "Test",
        "type": "action",
        "layers": [{
          "id": "lyr_donkey",
          "generator": { "provider": "cats.donkey", "params": { "pitch": 0.5 } }
        }],
        "groups": [{
          "id": "grp_master",
          "extensions": {
            "acme": {
              "fx": [{ "id": "fx_tape", "provider": "acme.tape", "params": { "drive": 0.4 } }]
            }
          }
        }]
      }]
    })";
  }
  std::vector<sprout::preview::ProviderRequirement> requirements;
  std::string requirementError;
  CHECK(sprout::preview::collectProviderRequirements(
      bankDirectory, requirements, requirementError));
  CHECK(requirementError.empty());
  CHECK(requirements.size() == 2);
  CHECK(requirements[0].id == "cats.donkey");
  CHECK(requirements[1].id == "acme.tape");

  createPackage(temporary.path, "valid", SPROUT_TEST_PROVIDER_LIBRARY,
                "test.gain", 1);
  createPackage(temporary.path, "bad-hash", SPROUT_TEST_PROVIDER_LIBRARY,
                "test.badhash", 1, "sha256:" + std::string(64, '0'));
  createPackage(temporary.path, "wrong-abi", SPROUT_TEST_PROVIDER_LIBRARY,
                "test.wrongabi", 2);
  createPackage(temporary.path, "lying-abi", SPROUT_TEST_PROVIDER_BAD_ABI_LIBRARY,
                "test.lyingabi", 1);
  createPackage(temporary.path, "wrong-version", SPROUT_TEST_PROVIDER_LIBRARY,
                "test.version", 1, {}, "2.0.0");
  createPackage(
      temporary.path, "wrong-platform", SPROUT_TEST_PROVIDER_LIBRARY,
      "test.platform", 1, {}, "1.0.0",
      sprout::preview::providerPlatform() == "win-x64" ? "mac-arm64"
                                                       : "win-x64");

  sprout::preview::ProviderRegistry registry({temporary.path}, true);
  std::string error;

  // Scanning reads manifests and hashes binaries, but never loads code.
  CHECK(registry.loadedCount() == 0);
  const auto& packages = registry.packages();
  CHECK(packages.size() >= 5);
  const auto validPackage = packages.find("test.gain");
  CHECK(validPackage != packages.end());
  if (validPackage != packages.end()) {
    CHECK(validPackage->second.hashVerified);
    CHECK(validPackage->second.usable);
  }
  const auto badHashPackage = packages.find("test.badhash");
  CHECK(badHashPackage != packages.end());
  if (badHashPackage != packages.end()) {
    CHECK(!badHashPackage->second.usable);
  }
  CHECK(hasIssue(registry, sprout::preview::ProviderIssueKind::HashMismatch,
                 "test.badhash"));
  CHECK(hasIssue(registry, sprout::preview::ProviderIssueKind::AbiMismatch,
                 "test.wrongabi"));
  CHECK(hasIssue(registry,
                 sprout::preview::ProviderIssueKind::UnsupportedPlatform,
                 "test.platform"));
  CHECK(!registry.snapshotHash().empty());
  CHECK(registry.snapshotVersion() == "1");

  // A valid package resolves and loads lazily.
  auto provider = registry.resolve("test.gain", error);
  CHECK(provider != nullptr);
  CHECK(error.empty());
  if (provider != nullptr) {
    CHECK(provider->abiVersion() == 1);
    CHECK(provider->manifest().id == "test.gain");
    CHECK(provider->functions().create != nullptr);
    CHECK(provider->functions().processEffect != nullptr);
  }
  CHECK(registry.loadedCount() == 1);

  // Missing provider is a diagnostic, not a crash.
  CHECK(registry.resolve("missing.provider", error) == nullptr);
  CHECK(!error.empty());
  CHECK(hasIssue(registry,
                 sprout::preview::ProviderIssueKind::MissingProvider,
                 "missing.provider"));

  // Version and hash requirements are checked against the manifest.
  CHECK(registry.resolve("test.gain", "9.9.9", "", error) == nullptr);
  CHECK(error.find("version") != std::string::npos);
  CHECK(hasIssue(registry, sprout::preview::ProviderIssueKind::VersionMismatch,
                 "test.gain"));
  CHECK(registry.resolve("test.gain", "1.0.0", "sha256:" + std::string(64, 'a'),
                         error) == nullptr);
  CHECK(error.find("hash") != std::string::npos);
  CHECK(hasIssue(
      registry, sprout::preview::ProviderIssueKind::HashRequirementMismatch,
      "test.gain"));

  // A bad content hash is rejected before any library is opened.
  const std::size_t loadedBeforeBadHash = registry.loadedCount();
  CHECK(registry.resolve("test.badhash", error) == nullptr);
  CHECK(error.find("hash") != std::string::npos);
  CHECK(registry.loadedCount() == loadedBeforeBadHash);

  // A package with no binary for this platform is unsupported, not a crash.
  CHECK(registry.resolve("test.platform", error) == nullptr);
  CHECK(error.find("binary") != std::string::npos);

  // A manifest that declares an unsupported ABI is rejected at scan time.
  CHECK(registry.resolve("test.wrongabi", error) == nullptr);
  CHECK(error.find("ABI") != std::string::npos);

  // A binary that lies about its ABI is rejected after probing.
  CHECK(registry.resolve("test.lyingabi", error) == nullptr);
  CHECK(error.find("reports ABI 2") != std::string::npos);
  CHECK(hasIssue(registry, sprout::preview::ProviderIssueKind::AbiMismatch,
                 "test.lyingabi"));

  const auto capabilities = registry.capabilitiesJson();
  CHECK(capabilities.value("kind", "") == "preview");
  CHECK(capabilitiesContain(capabilities, "test.gain"));

  // No hot reload: packages added after the scan require a rescan, which is
  // what plugin reinstantiation does in v1.
  createPackage(temporary.path, "late", SPROUT_TEST_PROVIDER_LIBRARY,
                "test.late", 1);
  CHECK(registry.resolve("test.late", error) == nullptr);
  registry.rescan();
  CHECK(registry.resolve("test.late", error) != nullptr);
  CHECK(capabilitiesContain(registry.capabilitiesJson(), "test.late"));

  if (failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("sprout provider registry tests passed\n");
  return 0;
}

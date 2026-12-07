#include "provider/ProviderRegistry.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <regex>
#include <set>
#include <sstream>
#include <utility>

#include "provider/Sha256.h"

namespace sprout::preview {
namespace {

constexpr const char* kManifestFileName = "provider.json";
constexpr const char* kRegistryVersion = "1";

const std::regex kIdPattern("^[a-z][a-z0-9_.-]*$");
const std::regex kVersionPattern(
    "^[0-9]+\\.[0-9]+\\.[0-9]+(?:[-+][0-9A-Za-z.-]+)?$");
const std::regex kParameterPattern("^[A-Za-z_][A-Za-z0-9_]{0,63}$");
const std::regex kHashPattern("^sha256:[a-f0-9]{64}$");

bool readJsonFile(const std::filesystem::path& path, nlohmann::json& out,
                  std::string& error) {
  std::ifstream stream(path);
  if (!stream) {
    error = "could not open " + path.string();
    return false;
  }
  try {
    stream >> out;
  } catch (const std::exception& exception) {
    error = "could not parse " + path.string() + ": " + exception.what();
    return false;
  }
  return true;
}

bool safeRelativePath(const std::string& text, std::filesystem::path& out) {
  if (text.empty()) return false;
  if (text.find('\\') != std::string::npos) return false;
  std::filesystem::path relative(text);
  if (relative.is_absolute() || relative.has_root_name() ||
      relative.has_root_directory()) {
    return false;
  }
  for (const auto& part : relative) {
    if (part == ".." || part.empty() || part == ".") return false;
  }
  out = relative;
  return true;
}

bool pathIsInside(const std::filesystem::path& candidate,
                  const std::filesystem::path& root) {
  std::error_code code;
  const auto rootPath = std::filesystem::weakly_canonical(root, code);
  if (code) return false;
  const auto candidatePath = std::filesystem::weakly_canonical(candidate, code);
  if (code) return false;
  auto relative = std::filesystem::relative(candidatePath, rootPath, code);
  if (code || relative.empty()) return false;
  const std::string relativeText = relative.generic_string();
  return relativeText != "." && relativeText.rfind("..", 0) != 0;
}

std::string joinPlatforms(const std::vector<ProviderBinary>& binaries) {
  std::string joined;
  for (const auto& binary : binaries) {
    if (!joined.empty()) joined += ", ";
    joined += binary.platform;
  }
  return joined;
}

bool parseManifest(const nlohmann::json& root, ProviderManifest& manifest,
                   std::string& error) {
  if (!root.is_object()) {
    error = "manifest is not a JSON object";
    return false;
  }

  const auto stringField = [&root](const char* key, std::string& target) {
    const auto found = root.find(key);
    if (found == root.end() || !found->is_string()) return false;
    target = found->get<std::string>();
    return true;
  };

  if (!stringField("schemaVersion", manifest.schemaVersion) ||
      manifest.schemaVersion != "1.0.0") {
    error = "schemaVersion must be \"1.0.0\"";
    return false;
  }
  if (!stringField("id", manifest.id) ||
      !std::regex_match(manifest.id, kIdPattern)) {
    error = "id is missing or invalid";
    return false;
  }
  if (!stringField("name", manifest.name) || manifest.name.empty()) {
    error = "name is missing";
    return false;
  }
  if (!stringField("kind", manifest.kind) ||
      (manifest.kind != "effect" && manifest.kind != "source")) {
    error = "kind must be \"effect\" or \"source\"";
    return false;
  }
  if (!stringField("version", manifest.version) ||
      !std::regex_match(manifest.version, kVersionPattern)) {
    error = "version is missing or invalid";
    return false;
  }
  if (root.contains("description") && root["description"].is_string()) {
    manifest.description = root["description"].get<std::string>();
  }

  const auto abi = root.find("abiVersion");
  if (abi == root.end() || !abi->is_number_integer()) {
    error = "abiVersion is missing";
    return false;
  }
  manifest.abiVersion = abi->get<int>();
  if (manifest.abiVersion < 1) {
    error = "abiVersion must be at least 1";
    return false;
  }

  const auto binaries = root.find("binaries");
  if (binaries == root.end() || !binaries->is_array() ||
      binaries->empty()) {
    error = "binaries must be a non-empty array";
    return false;
  }
  const std::set<std::string> allowedPlatforms = {
      "win-x64",   "win-arm64", "mac-x64",
      "mac-arm64", "linux-x64", "linux-arm64"};
  for (const auto& entry : *binaries) {
    if (!entry.is_object()) {
      error = "binaries entries must be objects";
      return false;
    }
    ProviderBinary binary;
    if (!entry.contains("platform") || !entry["platform"].is_string() ||
        !entry.contains("path") || !entry["path"].is_string() ||
        !entry.contains("hash") || !entry["hash"].is_string()) {
      error = "binaries entries need platform, path and hash";
      return false;
    }
    binary.platform = entry["platform"].get<std::string>();
    binary.path = entry["path"].get<std::string>();
    binary.hash = entry["hash"].get<std::string>();
    if (allowedPlatforms.count(binary.platform) == 0) {
      error = "unsupported platform \"" + binary.platform + "\"";
      return false;
    }
    std::filesystem::path unused;
    if (!safeRelativePath(binary.path, unused)) {
      error = "binary path \"" + binary.path + "\" is not package-relative";
      return false;
    }
    if (!std::regex_match(binary.hash, kHashPattern)) {
      error = "binary hash for " + binary.platform +
              " must be sha256:<64 hex>";
      return false;
    }
    manifest.binaries.push_back(std::move(binary));
  }

  const auto channels = root.find("channels");
  if (channels == root.end() || !channels->is_object() ||
      !channels->contains("in") || !channels->contains("out") ||
      !(*channels)["in"].is_number_integer() ||
      !(*channels)["out"].is_number_integer()) {
    error = "channels must contain integer in and out counts";
    return false;
  }
  manifest.channelsIn = (*channels)["in"].get<int>();
  manifest.channelsOut = (*channels)["out"].get<int>();
  if (manifest.channelsIn < 0 || manifest.channelsIn > 8 ||
      manifest.channelsOut < 1 || manifest.channelsOut > 8) {
    error = "channel counts are out of range";
    return false;
  }
  if (manifest.kind == "source" && manifest.channelsIn != 0) {
    error = "source providers must declare channels.in = 0";
    return false;
  }
  if (manifest.kind == "effect" && manifest.channelsIn < 1) {
    error = "effect providers must declare channels.in >= 1";
    return false;
  }

  const auto parameters = root.find("parameters");
  if (parameters == root.end() || !parameters->is_array()) {
    error = "parameters must be an array";
    return false;
  }
  for (const auto& entry : *parameters) {
    if (!entry.is_object() || !entry.contains("id") ||
        !entry["id"].is_string() || !entry.contains("label") ||
        !entry["label"].is_string() || !entry.contains("default") ||
        !entry["default"].is_number()) {
      error = "parameters entries need id, label and default";
      return false;
    }
    ProviderParameter parameter;
    parameter.id = entry["id"].get<std::string>();
    parameter.label = entry["label"].get<std::string>();
    parameter.defaultValue = entry["default"].get<double>();
    if (!std::regex_match(parameter.id, kParameterPattern)) {
      error = "invalid parameter id \"" + parameter.id + "\"";
      return false;
    }
    if (parameter.label.empty() || parameter.defaultValue < 0 ||
        parameter.defaultValue > 1) {
      error = "parameter \"" + parameter.id +
              "\" needs a label and a 0–1 default";
      return false;
    }
    manifest.parameters.push_back(std::move(parameter));
  }

  if (root.contains("latencySamples")) {
    if (!root["latencySamples"].is_number_integer() ||
        root["latencySamples"].get<int>() < 0) {
      error = "latencySamples must be a non-negative integer";
      return false;
    }
    manifest.latencySamples = root["latencySamples"].get<int>();
  }
  if (root.contains("tailSeconds")) {
    if (!root["tailSeconds"].is_number() ||
        root["tailSeconds"].get<double>() < 0) {
      error = "tailSeconds must be a non-negative number";
      return false;
    }
    manifest.tailSeconds = root["tailSeconds"].get<double>();
  }

  error.clear();
  return true;
}

std::string splitPathList(const char* value) {
  return value != nullptr ? std::string(value) : std::string();
}

}  // namespace

std::string providerPlatform() {
#if defined(_WIN32)
#if defined(_M_ARM64) || defined(__aarch64__)
  return "win-arm64";
#else
  return "win-x64";
#endif
#elif defined(__APPLE__)
#if defined(__aarch64__) || defined(__arm64__)
  return "mac-arm64";
#else
  return "mac-x64";
#endif
#elif defined(__linux__)
#if defined(__aarch64__) || defined(__arm64__)
  return "linux-arm64";
#else
  return "linux-x64";
#endif
#else
  return "unsupported";
#endif
}

std::vector<std::filesystem::path> defaultProviderDirectories() {
  std::vector<std::filesystem::path> directories;

  const std::string explicitPath = splitPathList(std::getenv("SPROUT_PROVIDER_PATH"));
  if (!explicitPath.empty()) {
#if defined(_WIN32)
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::size_t start = 0;
    while (start <= explicitPath.size()) {
      const std::size_t end = explicitPath.find(separator, start);
      const std::string part =
          explicitPath.substr(start, end == std::string::npos
                                          ? std::string::npos
                                          : end - start);
      if (!part.empty()) directories.emplace_back(part);
      if (end == std::string::npos) break;
      start = end + 1;
    }
  }

#if defined(_WIN32)
  const char* appData = std::getenv("APPDATA");
  if (appData != nullptr && appData[0] != '\0') {
    directories.emplace_back(std::filesystem::path(appData) / "Sprout" /
                             "providers");
  }
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  if (home != nullptr && home[0] != '\0') {
    directories.emplace_back(std::filesystem::path(home) / "Library" /
                             "Application Support" / "Sprout" / "providers");
  }
#else
  const char* xdgData = std::getenv("XDG_DATA_HOME");
  if (xdgData != nullptr && xdgData[0] != '\0') {
    directories.emplace_back(std::filesystem::path(xdgData) / "sprout" /
                             "providers");
  } else {
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] != '\0') {
      directories.emplace_back(std::filesystem::path(home) / ".local" /
                               "share" / "sprout" / "providers");
    }
  }
#endif

  std::vector<std::filesystem::path> unique;
  for (const auto& directory : directories) {
    if (std::find(unique.begin(), unique.end(), directory) == unique.end()) {
      unique.push_back(directory);
    }
  }
  return unique;
}

const char* providerIssueName(ProviderIssueKind kind) {
  switch (kind) {
    case ProviderIssueKind::None:
      return "none";
    case ProviderIssueKind::InvalidManifest:
      return "invalid_manifest";
    case ProviderIssueKind::DuplicateId:
      return "duplicate_id";
    case ProviderIssueKind::UnsupportedPlatform:
      return "unsupported_platform";
    case ProviderIssueKind::BinaryMissing:
      return "binary_missing";
    case ProviderIssueKind::BinaryOutsidePackage:
      return "binary_outside_package";
    case ProviderIssueKind::HashMismatch:
      return "hash_mismatch";
    case ProviderIssueKind::HashRequirementMismatch:
      return "hash_requirement_mismatch";
    case ProviderIssueKind::LoadFailed:
      return "load_failed";
    case ProviderIssueKind::AbiMismatch:
      return "abi_mismatch";
    case ProviderIssueKind::VersionMismatch:
      return "version_mismatch";
    case ProviderIssueKind::MissingProvider:
      return "missing_provider";
  }
  return "unknown";
}

ProviderRegistry::ProviderRegistry(
    std::vector<std::filesystem::path> directories, bool scanImmediately)
    : directories_(std::move(directories)) {
  if (scanImmediately) scanOnce();
}

void ProviderRegistry::rescan() { scanOnce(); }

void ProviderRegistry::scanOnce() {
  packages_.clear();
  loaded_.clear();
  issues_.clear();
  snapshotHash_.clear();

  std::set<std::string> visited;
  for (const auto& directory : directories_) {
    std::error_code code;
    if (!std::filesystem::is_directory(directory, code)) continue;
    const auto canonical = std::filesystem::weakly_canonical(directory, code);
    const std::string key = code ? directory.string() : canonical.string();
    if (!visited.insert(key).second) continue;
    try {
      scanRoot(directory);
    } catch (const std::exception& exception) {
      recordIssue(ProviderIssueKind::InvalidManifest,
                  directory.filename().string(),
                  "could not scan " + directory.string() + ": " +
                      exception.what());
    }
  }

  rebuildSnapshotHash();
}

void ProviderRegistry::scanRoot(const std::filesystem::path& root) {
  std::vector<std::filesystem::path> packageDirectories;
  std::error_code code;

  if (std::filesystem::is_regular_file(root / kManifestFileName, code)) {
    packageDirectories.push_back(root);
  }

  std::error_code iteratorError;
  for (std::filesystem::directory_iterator entry(root, iteratorError), end;
       !iteratorError && entry != end; entry.increment(iteratorError)) {
    std::error_code entryError;
    if (!entry->is_directory(entryError) || entryError) continue;
    if (std::filesystem::is_regular_file(entry->path() / kManifestFileName,
                                         entryError) &&
        !entryError) {
      packageDirectories.push_back(entry->path());
    }
  }

  for (const auto& packageDirectory : packageDirectories) {
    const auto manifestPath = packageDirectory / kManifestFileName;
    nlohmann::json json;
    std::string error;
    if (!readJsonFile(manifestPath, json, error)) {
      recordIssue(ProviderIssueKind::InvalidManifest,
                  packageDirectory.filename().string(), error);
      continue;
    }

    ProviderPackage package;
    package.packageDirectory = packageDirectory;
    if (!parseManifest(json, package.manifest, error)) {
      const std::string id = package.manifest.id.empty()
                                 ? packageDirectory.filename().string()
                                 : package.manifest.id;
      recordIssue(ProviderIssueKind::InvalidManifest, id,
                  packageDirectory.string() + ": " + error);
      continue;
    }

    const std::string id = package.manifest.id;
    if (packages_.count(id) != 0) {
      recordIssue(ProviderIssueKind::DuplicateId, id,
                  "provider \"" + id + "\" is registered more than once; " +
                      packageDirectory.string() + " was ignored");
      continue;
    }

    const ProviderBinary* selected = nullptr;
    const std::string platform = providerPlatform();
    for (const auto& binary : package.manifest.binaries) {
      if (binary.platform == platform) {
        selected = &binary;
        break;
      }
    }

    if (selected == nullptr) {
      package.issueKind = ProviderIssueKind::UnsupportedPlatform;
      package.issueMessage =
          "provider \"" + id + "\" has no " + platform +
          " binary (declares " + joinPlatforms(package.manifest.binaries) + ")";
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    std::filesystem::path relative;
    if (!safeRelativePath(selected->path, relative)) {
      package.issueKind = ProviderIssueKind::BinaryOutsidePackage;
      package.issueMessage = "provider \"" + id +
                             "\" binary path \"" + selected->path +
                             "\" is not package-relative";
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    package.binaryPath = packageDirectory / relative;
    if (!pathIsInside(package.binaryPath, packageDirectory)) {
      package.issueKind = ProviderIssueKind::BinaryOutsidePackage;
      package.issueMessage = "provider \"" + id +
                             "\" binary resolves outside its package directory";
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    if (!std::filesystem::is_regular_file(package.binaryPath)) {
      package.issueKind = ProviderIssueKind::BinaryMissing;
      package.issueMessage = "provider \"" + id + "\" binary is missing: " +
                             package.binaryPath.string();
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    std::string hashError;
    const std::string computed = sha256File(package.binaryPath, hashError);
    if (computed.empty()) {
      package.issueKind = ProviderIssueKind::BinaryMissing;
      package.issueMessage = "provider \"" + id + "\" binary could not be read: " +
                             hashError;
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    package.binaryHash = "sha256:" + computed;
    if (package.binaryHash != selected->hash) {
      package.issueKind = ProviderIssueKind::HashMismatch;
      package.issueMessage =
          "provider \"" + id + "\" binary hash does not match the manifest";
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    package.hashVerified = true;
    if (package.manifest.abiVersion !=
        static_cast<int>(SPROUT_PROVIDER_ABI_VERSION)) {
      package.issueKind = ProviderIssueKind::AbiMismatch;
      package.issueMessage =
          "provider \"" + id + "\" declares ABI " +
          std::to_string(package.manifest.abiVersion) +
          " but this host supports ABI " +
          std::to_string(SPROUT_PROVIDER_ABI_VERSION);
      recordIssue(package.issueKind, id, package.issueMessage);
      packages_.emplace(id, std::move(package));
      continue;
    }

    package.usable = true;
    packages_.emplace(id, std::move(package));
  }
}

void ProviderRegistry::recordIssue(ProviderIssueKind kind,
                                   const std::string& providerId,
                                   const std::string& message) {
  for (const auto& existing : issues_) {
    if (existing.kind == kind && existing.providerId == providerId &&
        existing.message == message) {
      return;
    }
  }
  issues_.push_back(ProviderIssue{kind, providerId, message});
}

std::shared_ptr<const LoadedProvider> ProviderRegistry::resolve(
    const std::string& id, std::string& error) {
  return resolve(id, {}, {}, error);
}

std::shared_ptr<const LoadedProvider> ProviderRegistry::resolve(
    const std::string& id, const std::string& version, const std::string& hash,
    std::string& error) {
  error.clear();

  const auto found = packages_.find(id);
  if (found == packages_.end()) {
    error = "provider \"" + id + "\" is not registered in the local registry";
    recordIssue(ProviderIssueKind::MissingProvider, id, error);
    return nullptr;
  }

  const ProviderPackage& package = found->second;
  if (package.issueKind != ProviderIssueKind::None) {
    error = package.issueMessage;
    return nullptr;
  }

  if (!version.empty() && version != package.manifest.version) {
    error = "provider \"" + id + "\" version " + package.manifest.version +
            " does not match required version " + version;
    recordIssue(ProviderIssueKind::VersionMismatch, id, error);
    return nullptr;
  }

  if (!hash.empty() && hash != package.binaryHash) {
    error = "provider \"" + id + "\" hash " + package.binaryHash +
            " does not match required hash " + hash;
    recordIssue(ProviderIssueKind::HashRequirementMismatch, id, error);
    return nullptr;
  }

  const auto loaded = loaded_.find(id);
  if (loaded != loaded_.end()) return loaded->second;

  std::shared_ptr<const LoadedProvider> provider;
  if (!loadPackage(package, provider, error)) {
    // A package that fails to load must not be advertised as a capability.
    found->second.usable = false;
    return nullptr;
  }
  loaded_.emplace(id, provider);
  return provider;
}

bool ProviderRegistry::loadPackage(
    const ProviderPackage& package,
    std::shared_ptr<const LoadedProvider>& out, std::string& error) {
  const std::string& id = package.manifest.id;

  if (package.manifest.abiVersion !=
      static_cast<int>(SPROUT_PROVIDER_ABI_VERSION)) {
    error = "provider \"" + id + "\" declares ABI " +
            std::to_string(package.manifest.abiVersion) +
            " but this host supports ABI " +
            std::to_string(SPROUT_PROVIDER_ABI_VERSION);
    recordIssue(ProviderIssueKind::AbiMismatch, id, error);
    return false;
  }

  auto library = std::make_shared<SharedLibrary>();
  if (!library->open(package.binaryPath, error)) {
    recordIssue(ProviderIssueKind::LoadFailed, id, error);
    return false;
  }

  ProviderFunctions functions;
  const auto symbol = [&library](const char* name) {
    return library->symbol(name);
  };

  functions.abiVersion = reinterpret_cast<ProviderFunctions::AbiVersionFn>(
      symbol("sprout_provider_abi_version"));
  functions.create = reinterpret_cast<ProviderFunctions::CreateFn>(
      symbol("sprout_provider_create"));
  functions.setParameter = reinterpret_cast<ProviderFunctions::SetParameterFn>(
      symbol("sprout_provider_set_param"));
  functions.destroy = reinterpret_cast<ProviderFunctions::DestroyFn>(
      symbol("sprout_provider_destroy"));

  if (package.manifest.kind == "effect") {
    functions.processEffect = reinterpret_cast<ProviderFunctions::EffectProcessFn>(
        symbol("sprout_effect_process"));
  } else {
    functions.processSource = reinterpret_cast<ProviderFunctions::SourceProcessFn>(
        symbol("sprout_source_process"));
  }

  if (functions.abiVersion == nullptr || functions.create == nullptr ||
      functions.setParameter == nullptr || functions.destroy == nullptr ||
      (package.manifest.kind == "effect" && functions.processEffect == nullptr) ||
      (package.manifest.kind == "source" && functions.processSource == nullptr)) {
    error = "provider \"" + id +
            "\" is missing one or more required ABI symbols";
    recordIssue(ProviderIssueKind::LoadFailed, id, error);
    library->close();
    return false;
  }

  const uint32_t abi = functions.abiVersion();
  if (abi != SPROUT_PROVIDER_ABI_VERSION ||
      abi != static_cast<uint32_t>(package.manifest.abiVersion)) {
    error = "provider \"" + id + "\" reports ABI " + std::to_string(abi) +
            " but the manifest declares " +
            std::to_string(package.manifest.abiVersion) + " and this host " +
            "supports " + std::to_string(SPROUT_PROVIDER_ABI_VERSION);
    recordIssue(ProviderIssueKind::AbiMismatch, id, error);
    library->close();
    return false;
  }

  auto provider = std::make_shared<LoadedProvider>();
  provider->manifest_ = package.manifest;
  provider->functions_ = functions;
  provider->abiVersion_ = abi;
  provider->library_ = std::move(library);
  out = std::move(provider);
  return true;
}

nlohmann::json ProviderRegistry::capabilitiesJson() const {
  nlohmann::json capabilities;
  capabilities["schemaVersion"] = "1.0.0";
  capabilities["name"] = "Sprout Preview";
  capabilities["kind"] = "preview";
  capabilities["codecs"] = nlohmann::json::array({"wav", "ogg"});
  capabilities["standardFx"] = nlohmann::json::array();
  capabilities["providers"] = nlohmann::json::array();

  for (const auto& [id, package] : packages_) {
    if (!package.usable) continue;
    capabilities["providers"].push_back({{"id", id},
                                         {"version", package.manifest.version},
                                         {"hash", package.binaryHash}});
  }
  return capabilities;
}

nlohmann::json ProviderRegistry::issuesJson() const {
  nlohmann::json result = nlohmann::json::array();
  for (const auto& issue : issues_) {
    result.push_back({{"code", providerIssueName(issue.kind)},
                      {"provider", issue.providerId},
                      {"message", issue.message}});
  }
  return result;
}

std::string ProviderRegistry::snapshotVersion() const {
  return kRegistryVersion;
}

void ProviderRegistry::rebuildSnapshotHash() {
  std::ostringstream joined;
  joined << kRegistryVersion;
  for (const auto& [id, package] : packages_) {
    joined << ';' << id << '|' << package.manifest.version << '|'
           << package.manifest.abiVersion << '|' << package.binaryHash;
  }
  const std::string text = joined.str();
  snapshotHash_ = "sha256:" + sha256Hex(text.data(), text.size());
}

bool collectProviderRequirements(
    const std::filesystem::path& bankPath,
    std::vector<ProviderRequirement>& requirements, std::string& error,
    const std::string& eventId) {
  requirements.clear();
  error.clear();

  std::filesystem::path manifestPath(bankPath);
  if (std::filesystem::is_directory(manifestPath)) {
    manifestPath /= "bank.json";
  }

  nlohmann::json root;
  if (!readJsonFile(manifestPath, root, error)) return false;
  if (!root.contains("events") || !root["events"].is_array()) {
    error = manifestPath.string() + " has no events array";
    return false;
  }

  const auto add = [&requirements](const std::string& id,
                                   const std::string& context) {
    if (id.empty()) return;
    for (const auto& existing : requirements) {
      if (existing.id == id) return;
    }
    requirements.push_back(ProviderRequirement{id, context});
  };

  const auto addFxArray = [&add](const nlohmann::json& value,
                                 const std::string& context) {
    if (!value.is_array()) return;
    for (const auto& entry : value) {
      if (!entry.is_object() || !entry.contains("provider") ||
          !entry["provider"].is_string()) {
        continue;
      }
      add(entry["provider"].get<std::string>(), context);
    }
  };

  std::function<void(const nlohmann::json&, const std::string&)>
      walkExtensions;
  walkExtensions = [&walkExtensions, &add, &addFxArray](
                       const nlohmann::json& extensions,
                       const std::string& context) {
    if (!extensions.is_object()) return;
    for (auto entry = extensions.begin(); entry != extensions.end(); ++entry) {
      if (!entry.value().is_object()) continue;
      if (entry.value().contains("fx")) {
        addFxArray(entry.value()["fx"], context + " extensions." +
                                            entry.key() + ".fx");
      }
      walkExtensions(entry.value(), context + " extensions." + entry.key());
    }
  };

  for (const auto& event : root["events"]) {
    if (!event.is_object()) continue;
    if (!eventId.empty()) {
      if (!event.contains("id") || !event["id"].is_string() ||
          event["id"].get<std::string>() != eventId) {
        continue;
      }
    }

    const std::string id = event.value("id", "?");
    const std::string context = "event \"" + id + "\"";

    if (event.contains("layers") && event["layers"].is_array()) {
      for (const auto& layer : event["layers"]) {
        if (!layer.is_object() || !layer.contains("generator") ||
            !layer["generator"].is_object()) {
          continue;
        }
        const auto& generator = layer["generator"];
        if (generator.contains("provider") && generator["provider"].is_string()) {
          add(generator["provider"].get<std::string>(),
              context + " layer \"" + layer.value("id", "?") + "\" generator");
        }
      }
    }

    if (event.contains("fx")) {
      addFxArray(event["fx"], context + " fx");
    }

    if (event.contains("groups") && event["groups"].is_array()) {
      for (const auto& group : event["groups"]) {
        if (!group.is_object()) continue;
        const std::string groupId = group.value("id", "?");
        if (group.contains("fx")) {
          addFxArray(group["fx"], context + " group \"" + groupId + "\" fx");
        }
        if (group.contains("extensions")) {
          walkExtensions(group["extensions"],
                         context + " group \"" + groupId + "\"");
        }
      }
    }

    if (event.contains("extensions")) {
      walkExtensions(event["extensions"], context);
    }
  }

  return true;
}

}  // namespace sprout::preview

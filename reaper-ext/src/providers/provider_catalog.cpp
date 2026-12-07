#include "providers/provider_catalog.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <utility>
#include <vector>

#include "jsonparse.h"

namespace sprout::providers {
namespace {

using Json = wdl_json_element;

const Json* member(const Json* object, const char* name) {
  return object != nullptr ? object->get_item_by_name(name) : nullptr;
}

std::string stringValue(const Json* value, const std::string& fallback = {}) {
  if (value == nullptr) return fallback;
  const char* text = value->get_string_value();
  return text != nullptr ? std::string(text) : fallback;
}

double numberValue(const Json* value, double fallback) {
  if (value == nullptr || value->m_value == nullptr) return fallback;
  return std::atof(value->m_value);
}

int integerValue(const Json* value, int fallback) {
  return static_cast<int>(numberValue(value, static_cast<double>(fallback)));
}

int arraySize(const Json* value) {
  if (value == nullptr || !value->is_array()) return 0;
  return value->m_array->GetSize();
}

const Json* arrayItem(const Json* value, int index) {
  if (value == nullptr || !value->is_array()) return nullptr;
  return value->enum_item(index);
}

bool validProviderId(const std::string& value) {
  if (value.empty() || value.size() > 128) return false;
  const auto lower = [](char character) {
    return character >= 'a' && character <= 'z';
  };
  if (!lower(value.front())) return false;
  for (const char character : value) {
    if (!lower(character) && !(character >= '0' && character <= '9') &&
        character != '.' && character != '_' && character != '-') {
      return false;
    }
  }
  return true;
}

struct Binary {
  std::string platform;
  std::string path;
  std::string hash;
};

bool validHash(const std::string& value) {
  return value.size() == 71 && value.rfind("sha256:", 0) == 0;
}

bool safeRelativePath(const std::string& text, std::filesystem::path& out) {
  if (text.empty() || text.find('\\') != std::string::npos) return false;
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

bool parseDocument(
    const std::string& text, Provider& provider,
    std::vector<Binary>& binaries, std::string& error) {
  wdl_json_parser parser;
  Json* root = parser.parse(text.data(), static_cast<int>(text.size()));
  if (root == nullptr || !root->is_object()) {
    if (root != nullptr) parser.dispose_element(root);
    error = "provider.json is not a JSON object";
    return false;
  }

  const auto fail = [&](const std::string& message) {
    error = message;
    parser.dispose_element(root);
    return false;
  };

  const std::string schemaVersion = stringValue(member(root, "schemaVersion"));
  if (!schemaVersion.empty() && schemaVersion != "1.0.0") {
    return fail("schemaVersion must be \"1.0.0\"");
  }

  provider = Provider{};
  provider.id = stringValue(member(root, "id"));
  provider.name = stringValue(member(root, "name"));
  provider.kind = stringValue(member(root, "kind"));
  provider.version = stringValue(member(root, "version"));
  provider.abiVersion = integerValue(member(root, "abiVersion"), 0);

  if (!validProviderId(provider.id)) {
    return fail("id is missing or is not a lowercase provider id");
  }
  if (provider.name.empty()) return fail("name is missing");
  if (provider.kind != "effect" && provider.kind != "source") {
    return fail("kind must be \"effect\" or \"source\"");
  }
  if (provider.version.empty()) return fail("version is missing");
  if (provider.abiVersion < 1) return fail("abiVersion must be at least 1");

  const Json* binariesJson = member(root, "binaries");
  if (binariesJson == nullptr || !binariesJson->is_array() ||
      arraySize(binariesJson) == 0) {
    return fail("binaries must be a non-empty array");
  }
  for (int index = 0; index < arraySize(binariesJson); index += 1) {
    const Json* entry = arrayItem(binariesJson, index);
    if (entry == nullptr || !entry->is_object()) {
      return fail("binaries entries must be objects");
    }
    const std::string platform = stringValue(member(entry, "platform"));
    const std::string path = stringValue(member(entry, "path"));
    const std::string hash = stringValue(member(entry, "hash"));
    std::filesystem::path relative;
    if (platform.empty() || !safeRelativePath(path, relative) ||
        !validHash(hash)) {
      return fail("binaries entries need a platform, package-relative path and "
                  "sha256 hash");
    }
    binaries.push_back({platform, path, hash});
    provider.platformHashes[platform] = hash;
  }

  const auto currentHash = provider.platformHashes.find(platformKey());
  if (currentHash != provider.platformHashes.end()) {
    provider.hash = currentHash->second;
  } else if (!provider.platformHashes.empty()) {
    provider.hash = provider.platformHashes.begin()->second;
  }

  const Json* parametersJson = member(root, "parameters");
  if (parametersJson == nullptr || !parametersJson->is_array()) {
    return fail("parameters must be an array");
  }
  std::set<std::string> parameterIds;
  for (int index = 0; index < arraySize(parametersJson); index += 1) {
    const Json* entry = arrayItem(parametersJson, index);
    if (entry == nullptr || !entry->is_object()) {
      return fail("parameters entries must be objects");
    }
    Parameter parameter;
    parameter.id = stringValue(member(entry, "id"));
    parameter.label = stringValue(member(entry, "label"));
    parameter.defaultValue = numberValue(member(entry, "default"), 0.0);
    if (parameter.id.empty() || parameter.label.empty()) {
      return fail("parameters entries need id and label");
    }
    if (parameter.defaultValue < 0 || parameter.defaultValue > 1) {
      return fail("parameter \"" + parameter.id + "\" default must be 0..1");
    }
    if (!parameterIds.insert(parameter.id).second) {
      return fail("parameter \"" + parameter.id + "\" is declared twice");
    }
    provider.parameters.push_back(std::move(parameter));
  }

  parser.dispose_element(root);
  error.clear();
  return true;
}

bool hasPlatformBinary(const std::filesystem::path& packageDirectory,
                       const std::vector<Binary>& binaries) {
  const std::string platform = platformKey();
  for (const auto& entry : binaries) {
    if (entry.platform != platform) continue;
    std::filesystem::path relative;
    if (!safeRelativePath(entry.path, relative)) return false;
    std::error_code code;
    return std::filesystem::is_regular_file(packageDirectory / relative, code);
  }
  return false;
}

}  // namespace

const Provider* Catalog::find(const std::string& id) const {
  const auto entry = providers.find(id);
  return entry == providers.end() ? nullptr : &entry->second;
}

std::string platformKey() {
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

std::vector<std::filesystem::path> defaultDirectories() {
  std::vector<std::filesystem::path> directories;

  if (const char* explicitPath = std::getenv("SPROUT_PROVIDER_PATH")) {
    const std::string text(explicitPath);
#if defined(_WIN32)
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::size_t start = 0;
    while (start <= text.size()) {
      const std::size_t end = text.find(separator, start);
      const std::string part =
          text.substr(start, end == std::string::npos ? std::string::npos
                                                      : end - start);
      if (!part.empty()) directories.emplace_back(part);
      if (end == std::string::npos) break;
      start = end + 1;
    }
  }

#if defined(_WIN32)
  if (const char* appData = std::getenv("APPDATA")) {
    directories.emplace_back(std::filesystem::path(appData) / "Sprout" /
                             "providers");
  }
#elif defined(__APPLE__)
  if (const char* home = std::getenv("HOME")) {
    directories.emplace_back(std::filesystem::path(home) / "Library" /
                             "Application Support" / "Sprout" / "providers");
  }
#else
  if (const char* xdg = std::getenv("XDG_DATA_HOME")) {
    directories.emplace_back(std::filesystem::path(xdg) / "sprout" /
                             "providers");
  } else if (const char* home = std::getenv("HOME")) {
    directories.emplace_back(std::filesystem::path(home) / ".local" / "share" /
                             "sprout" / "providers");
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

bool parseManifest(const std::string& text, Provider& provider,
                   std::string& error) {
  std::vector<Binary> binaries;
  return parseDocument(text, provider, binaries, error);
}

bool parseCapabilities(const std::string& text, Capabilities& capabilities,
                       std::string& error) {
  wdl_json_parser parser;
  Json* root = parser.parse(text.data(), static_cast<int>(text.size()));
  if (root == nullptr || !root->is_object()) {
    if (root != nullptr) parser.dispose_element(root);
    error = "capability manifest is not a JSON object";
    return false;
  }

  const auto fail = [&](const std::string& message) {
    error = message;
    parser.dispose_element(root);
    return false;
  };

  capabilities = Capabilities{};
  capabilities.name = stringValue(member(root, "name"));
  capabilities.kind = stringValue(member(root, "kind"));

  const Json* codecs = member(root, "codecs");
  if (codecs == nullptr || !codecs->is_array()) {
    return fail("codecs must be an array");
  }
  for (int index = 0; index < arraySize(codecs); index += 1) {
    const Json* entry = arrayItem(codecs, index);
    const std::string codec = stringValue(entry);
    if (codec.empty()) return fail("codecs entries must be strings");
    capabilities.codecs.push_back(codec);
  }

  const Json* standardFx = member(root, "standardFx");
  if (standardFx == nullptr || !standardFx->is_array()) {
    return fail("standardFx must be an array");
  }
  for (int index = 0; index < arraySize(standardFx); index += 1) {
    const Json* entry = arrayItem(standardFx, index);
    const std::string type = stringValue(entry);
    if (type.empty()) return fail("standardFx entries must be strings");
    capabilities.standardFx.push_back(type);
  }

  const Json* providers = member(root, "providers");
  if (providers == nullptr || !providers->is_array()) {
    return fail("providers must be an array");
  }
  for (int index = 0; index < arraySize(providers); index += 1) {
    const Json* entry = arrayItem(providers, index);
    if (entry == nullptr || !entry->is_object()) {
      return fail("providers entries must be objects");
    }
    CapabilityProvider provider;
    provider.id = stringValue(member(entry, "id"));
    provider.version = stringValue(member(entry, "version"));
    provider.hash = stringValue(member(entry, "hash"));
    if (!validProviderId(provider.id) || provider.version.empty() ||
        !validHash(provider.hash)) {
      return fail("providers entries need id, version and sha256 hash");
    }
    capabilities.providers.push_back(std::move(provider));
  }

  parser.dispose_element(root);
  error.clear();
  return true;
}

bool loadCapabilitiesFile(const std::filesystem::path& path,
                          Capabilities& capabilities, std::string& error) {
  std::ifstream stream(path);
  if (!stream) {
    error = "could not open " + path.string();
    return false;
  }
  const std::string text((std::istreambuf_iterator<char>(stream)),
                         std::istreambuf_iterator<char>());
  return parseCapabilities(text, capabilities, error);
}

Catalog scan(const std::vector<std::filesystem::path>& directories) {
  Catalog catalog;

  for (const auto& directory : directories) {
    std::error_code code;
    if (!std::filesystem::is_directory(directory, code)) continue;

    std::vector<std::filesystem::path> packageDirectories;
    if (std::filesystem::is_regular_file(directory / "provider.json", code)) {
      packageDirectories.push_back(directory);
    }

    std::error_code iteratorError;
    for (std::filesystem::directory_iterator entry(directory, iteratorError),
         end;
         !iteratorError && entry != end; entry.increment(iteratorError)) {
      std::error_code entryError;
      if (!entry->is_directory(entryError) || entryError) continue;
      if (std::filesystem::is_regular_file(entry->path() / "provider.json",
                                           entryError) &&
          !entryError) {
        packageDirectories.push_back(entry->path());
      }
    }

    for (const auto& packageDirectory : packageDirectories) {
      std::ifstream stream(packageDirectory / "provider.json");
      if (!stream) continue;
      const std::string text((std::istreambuf_iterator<char>(stream)),
                             std::istreambuf_iterator<char>());
      Provider provider;
      std::vector<Binary> binaries;
      std::string error;
      if (!parseDocument(text, provider, binaries, error)) continue;
      if (catalog.providers.count(provider.id) != 0) continue;
      provider.platformBinary = hasPlatformBinary(packageDirectory, binaries);
      catalog.providers.emplace(provider.id, std::move(provider));
    }
  }

  return catalog;
}

}  // namespace sprout::providers
